/* Framebuffer Graphics Driver
 * Linear framebuffer with double buffering, drawing primitives, and text console
 */

#include <drivers/framebuffer.h>
#include <drivers/fb_font.h>
#include <drivers/fb_font_segoe.h>
#include <drivers/serial.h>
#include <drivers/pci.h>
#include <kernel/kernel.h>
#include <mm/vmm.h>
#include <mm/pmm.h>
#include <mm/heap.h>
#include <string.h>

static framebuffer_t fb;
static int fb_available = 0;
static int fb_swap_deferred = 0;
static volatile int fb_dirty = 0;

static void (*vram_pre_hook)(void) = NULL;
static void (*vram_post_hook)(void) = NULL;

static int clip_x = 0, clip_y = 0, clip_w = 0, clip_h = 0;

void fb_set_clip(int x, int y, int w, int h)
{
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > (int)fb.width) w = (int)fb.width - x;
    if (y + h > (int)fb.height) h = (int)fb.height - y;
    clip_x = x;
    clip_y = y;
    clip_w = (w > 0) ? w : 0;
    clip_h = (h > 0) ? h : 0;
}

void fb_get_clip(int *x, int *y, int *w, int *h)
{
    if (x) *x = clip_x;
    if (y) *y = clip_y;
    if (w) *w = clip_w;
    if (h) *h = clip_h;
}

void fb_reset_clip(void)
{
    clip_x = 0;
    clip_y = 0;
    clip_w = (int)fb.width;
    clip_h = (int)fb.height;
}

void fb_copy_rect(int x, int y, int w, int h)
{
    if (!fb_available || fb.back_buffer == fb.addr) return;
    if (w <= 0 || h <= 0) return;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > (int)fb.width) w = (int)fb.width - x;
    if (y + h > (int)fb.height) h = (int)fb.height - y;
    if (w <= 0 || h <= 0) return;

    uint32_t stride = fb.pitch >> 2;
    for (int row = 0; row < h; row++) {
        memcpy(&fb.addr[(uint32_t)(y + row) * stride + (uint32_t)x],
               &fb.back_buffer[(uint32_t)(y + row) * stride + (uint32_t)x],
               (uint32_t)w * 4);
    }
}

void fb_set_vram_hooks(void (*pre)(void), void (*post)(void))
{
    vram_pre_hook = pre;
    vram_post_hook = post;
}


#define FB_SCROLLBACK_LINES 1000
#define FB_MAX_COLS         128

typedef struct {
    char ch;
    uint32_t fg;
    uint32_t bg;
} fb_cell_t;

static fb_cell_t (*fb_scrollback)[FB_MAX_COLS] = NULL;
static uint32_t fb_sb_write = 0;
static uint32_t fb_sb_count = 0;
static uint32_t fb_sb_offset = 0;


static fb_cell_t fb_screen[48][FB_MAX_COLS];


static int fb_dirty_x0, fb_dirty_y0, fb_dirty_x1, fb_dirty_y1;
static int fb_dirty_full = 0;

static void fb_dirty_reset(void)
{
    fb_dirty_x0 = 0x7FFFFFFF;
    fb_dirty_y0 = 0x7FFFFFFF;
    fb_dirty_x1 = 0;
    fb_dirty_y1 = 0;
    fb_dirty_full = 0;
}

void fb_dirty_mark(int x, int y, int w, int h)
{
    if (x < fb_dirty_x0) fb_dirty_x0 = x;
    if (y < fb_dirty_y0) fb_dirty_y0 = y;
    if (x + w > fb_dirty_x1) fb_dirty_x1 = x + w;
    if (y + h > fb_dirty_y1) fb_dirty_y1 = y + h;
    fb_dirty = 1;
}

static void fb_dirty_mark_full(void)
{
    fb_dirty_full = 1;
}


#define FB_VIRT_BASE    0xE0100000


#define BGA_INDEX_PORT      0x01CE
#define BGA_DATA_PORT       0x01CF

#define BGA_REG_ID          0x00
#define BGA_REG_XRES        0x01
#define BGA_REG_YRES        0x02
#define BGA_REG_BPP         0x03
#define BGA_REG_ENABLE      0x04
#define BGA_REG_BANK        0x05
#define BGA_REG_VIRT_WIDTH  0x06
#define BGA_REG_VIRT_HEIGHT 0x07
#define BGA_REG_X_OFFSET    0x08
#define BGA_REG_Y_OFFSET    0x09

#define BGA_DISABLED        0x00
#define BGA_ENABLED         0x01
#define BGA_LFB_ENABLED     0x40

#define BGA_ID_MIN          0xB0C0
#define BGA_ID_MAX          0xB0C5

static void bga_write(uint16_t reg, uint16_t val)
{
    outw(BGA_INDEX_PORT, reg);
    outw(BGA_DATA_PORT, val);
}

static uint16_t bga_read(uint16_t reg)
{
    outw(BGA_INDEX_PORT, reg);
    return inw(BGA_DATA_PORT);
}



int fb_init(uint32_t phys_addr, uint32_t width, uint32_t height,
            uint32_t pitch, uint8_t bpp)
{
    if (bpp != 32) {
        serial_puts("[FB] ERROR: Only 32bpp supported\n");
        return -1;
    }

    fb.phys_addr = phys_addr;
    fb.width = width;
    fb.height = height;
    fb.pitch = pitch;
    fb.bpp = bpp;
    fb.size = pitch * height;

    serial_puts("[FB] Mapping framebuffer: phys=");
    serial_printf("0x%x", phys_addr);
    serial_printf(" size=0x%x", fb.size);
    serial_printf(" %dx%d\n", width, height);


    uint32_t pages = (fb.size + PAGE_SIZE - 1) / PAGE_SIZE;
    for (uint32_t i = 0; i < pages; i++) {
        uint32_t virt = FB_VIRT_BASE + (i * PAGE_SIZE);
        uint32_t phys = phys_addr + (i * PAGE_SIZE);
        vmm_map_page(virt, phys, PAGE_PRESENT | PAGE_WRITE | PAGE_PWT | PAGE_PCD);
    }

    fb.addr = (uint32_t *)FB_VIRT_BASE;


    fb.back_buffer = (uint32_t *)kmalloc(fb.size);
    if (!fb.back_buffer) {
        serial_puts("[FB] ERROR: Failed to allocate back buffer\n");

        fb.back_buffer = fb.addr;
    }


    fb.text_cols = width / FB_FONT_WIDTH;
    fb.text_rows = height / FB_FONT_HEIGHT;
    fb.cursor_x = 0;
    fb.cursor_y = 0;
    fb.fg_color = FB_TERM_FG;
    fb.bg_color = FB_TERM_BG;
    fb.cursor_visible = 1;

    fb_available = 1;
    fb_reset_clip();


    fb_scrollback = (fb_cell_t (*)[FB_MAX_COLS])kmalloc(
        FB_SCROLLBACK_LINES * FB_MAX_COLS * sizeof(fb_cell_t));
    if (!fb_scrollback) {
        serial_puts("[FB] WARNING: Failed to allocate scrollback\n");
    } else {
        memset(fb_scrollback, 0, FB_SCROLLBACK_LINES * FB_MAX_COLS * sizeof(fb_cell_t));
    }


    fb_dirty_reset();


    fb_clear(fb.bg_color);
    fb_swap_buffers();

    serial_printf("[FB] Console: %dx%d chars\n", fb.text_cols, fb.text_rows);
    serial_puts("[FB] Framebuffer initialized\n");

    return 0;
}

int fb_init_bga(uint32_t width, uint32_t height)
{

    uint16_t bga_id = bga_read(BGA_REG_ID);
    serial_printf("[FB] BGA ID: 0x%x\n", bga_id);

    if (bga_id < BGA_ID_MIN || bga_id > BGA_ID_MAX) {
        serial_puts("[FB] BGA device not found\n");
        return -1;
    }


    pci_device_t *vga_dev = pci_find_device_by_class(PCI_CLASS_DISPLAY, 0x00);
    if (!vga_dev) {
        serial_puts("[FB] No VGA PCI device found\n");
        return -1;
    }

    uint32_t fb_phys = vga_dev->bar[0] & 0xFFFFFFF0;
    serial_printf("[FB] VGA PCI: vendor=0x%x device=0x%x BAR0=0x%x\n",
                  vga_dev->vendor_id, vga_dev->device_id, fb_phys);

    if (fb_phys == 0) {
        serial_puts("[FB] BAR0 is zero, cannot map framebuffer\n");
        return -1;
    }


    bga_write(BGA_REG_ENABLE, BGA_DISABLED);
    bga_write(BGA_REG_XRES, (uint16_t)width);
    bga_write(BGA_REG_YRES, (uint16_t)height);
    bga_write(BGA_REG_BPP, 32);
    bga_write(BGA_REG_VIRT_WIDTH, (uint16_t)width);
    bga_write(BGA_REG_VIRT_HEIGHT, (uint16_t)height);
    bga_write(BGA_REG_X_OFFSET, 0);
    bga_write(BGA_REG_Y_OFFSET, 0);
    bga_write(BGA_REG_ENABLE, BGA_ENABLED | BGA_LFB_ENABLED);

    serial_printf("[FB] BGA mode set: %dx%dx32\n", width, height);


    uint32_t pitch = width * 4;

    return fb_init(fb_phys, width, height, pitch, 32);
}

int fb_is_available(void)
{
    return fb_available;
}

framebuffer_t *fb_get_info(void)
{
    return &fb;
}



void fb_swap_buffers(void)
{
    if (!fb_available) return;

    if (fb.back_buffer != fb.addr) {
        if (vram_pre_hook) vram_pre_hook();
        uint32_t *src = fb.back_buffer;
        uint32_t *dst = fb.addr;
        uint32_t dwords = fb.size >> 2;
        __asm__ volatile(
            "cld\n"
            "rep movsl\n"
            : "+S"(src), "+D"(dst), "+c"(dwords)
            :
            : "memory"
        );
        if (vram_post_hook) vram_post_hook();
    }
}

void fb_flush(void)
{
    if (!fb_available || !fb_dirty) return;
    fb_dirty = 0;

    if (fb.back_buffer == fb.addr) return;

    if (fb_dirty_full) {
        fb_swap_buffers();
        fb_dirty_reset();
        return;
    }

    if (vram_pre_hook) vram_pre_hook();

    if (fb_dirty_x0 >= fb_dirty_x1 || fb_dirty_y0 >= fb_dirty_y1) {
        fb_dirty_reset();
        return;
    }
    if (fb_dirty_x1 > (int)fb.width) fb_dirty_x1 = (int)fb.width;
    if (fb_dirty_y1 > (int)fb.height) fb_dirty_y1 = (int)fb.height;
    if (fb_dirty_x0 < 0) fb_dirty_x0 = 0;
    if (fb_dirty_y0 < 0) fb_dirty_y0 = 0;
    if (fb_dirty_x0 > (int)fb.width) fb_dirty_x0 = (int)fb.width;
    if (fb_dirty_y0 > (int)fb.height) fb_dirty_y0 = (int)fb.height;
    if (fb_dirty_x0 >= fb_dirty_x1 || fb_dirty_y0 >= fb_dirty_y1) {
        fb_dirty_reset();
        return;
    }

    uint32_t pitch_dwords = fb.pitch >> 2;
    uint32_t size_dwords = fb.size >> 2;

    if (pitch_dwords == 0 || (uint32_t)fb.height * pitch_dwords > size_dwords ||
        (uint32_t)fb.width > pitch_dwords) {
        fb_swap_buffers();
        fb_dirty_reset();
        return;
    }

    for (int y = fb_dirty_y0; y < fb_dirty_y1; y++) {
        uint32_t row_off = (uint32_t)y * pitch_dwords + (uint32_t)fb_dirty_x0;
        uint32_t count = (uint32_t)(fb_dirty_x1 - fb_dirty_x0);
        if (row_off > size_dwords || count > size_dwords - row_off) {
            if (row_off > size_dwords) break;
            count = size_dwords - row_off;
        }
        uint32_t *src = fb.back_buffer + row_off;
        uint32_t *dst = fb.addr + row_off;
        memcpy(dst, src, count * 4);
    }

    if (vram_post_hook) vram_post_hook();
    fb_dirty_reset();
}

void fb_clear(uint32_t color)
{
    if (!fb_available) return;

    uint32_t *buf = fb.back_buffer;
    uint32_t pixels = fb.size >> 2;


    __asm__ volatile(
        "cld\n"
        "rep stosl\n"
        : "+D"(buf), "+c"(pixels)
        : "a"(color)
        : "memory"
    );
    fb_dirty_mark_full();
}



void fb_draw_hline(int x, int y, int width, uint32_t color)
{
    if (!fb_available || clip_w <= 0 || clip_h <= 0) return;
    if (y < 0 || y >= (int)fb.height) return;
    if (x < 0) { width += x; x = 0; }
    if (x + width > (int)fb.width) width = (int)fb.width - x;
    if (y < clip_y || y >= clip_y + clip_h) return;
    if (x < clip_x) { width -= clip_x - x; x = clip_x; }
    if (x + width > clip_x + clip_w) width = clip_x + clip_w - x;
    if (width <= 0) return;

    uint32_t *ptr = &fb.back_buffer[y * (fb.pitch >> 2) + x];
    for (int i = 0; i < width; i++) {
        *ptr++ = color;
    }
    fb_dirty_mark(x, y, width, 1);
}

void fb_draw_vline(int x, int y, int height, uint32_t color)
{
    if (!fb_available || clip_w <= 0 || clip_h <= 0) return;
    if (x < 0 || x >= (int)fb.width) return;
    if (y < 0) { height += y; y = 0; }
    if (y + height > (int)fb.height) height = (int)fb.height - y;
    if (x < clip_x || x >= clip_x + clip_w) return;
    if (y < clip_y) { height -= clip_y - y; y = clip_y; }
    if (y + height > clip_y + clip_h) height = clip_y + clip_h - y;
    if (height <= 0) return;

    uint32_t stride = fb.pitch >> 2;
    uint32_t *ptr = &fb.back_buffer[y * stride + x];
    for (int i = 0; i < height; i++) {
        *ptr = color;
        ptr += stride;
    }
}

void fb_draw_rect(int x, int y, int w, int h, uint32_t color)
{
    if (!fb_available) return;
    fb_draw_hline(x, y, w, color);
    fb_draw_hline(x, y + h - 1, w, color);
    fb_draw_vline(x, y, h, color);
    fb_draw_vline(x + w - 1, y, h, color);
}

void fb_fill_rect(int x, int y, int w, int h, uint32_t color)
{
    if (!fb_available) return;
    for (int i = 0; i < h; i++) {
        fb_draw_hline(x, y + i, w, color);
    }
    fb_dirty_mark(x, y, w, h);
}

void fb_draw_line(int x0, int y0, int x1, int y1, uint32_t color)
{
    if (!fb_available) return;


    int dx = x1 - x0;
    int dy = y1 - y0;
    int sx = (dx > 0) ? 1 : -1;
    int sy = (dy > 0) ? 1 : -1;
    if (dx < 0) dx = -dx;
    if (dy < 0) dy = -dy;

    int err = dx - dy;
    uint32_t stride = fb.pitch >> 2;

    while (1) {
        if (x0 >= 0 && x0 < (int)fb.width && y0 >= 0 && y0 < (int)fb.height &&
            x0 >= clip_x && x0 < clip_x + clip_w &&
            y0 >= clip_y && y0 < clip_y + clip_h) {
            fb.back_buffer[y0 * stride + x0] = color;
        }

        if (x0 == x1 && y0 == y1) break;

        int e2 = 2 * err;
        if (e2 > -dy) {
            err -= dy;
            x0 += sx;
        }
        if (e2 < dx) {
            err += dx;
            y0 += sy;
        }
    }
}



static inline uint32_t fb_blend_rgb(uint32_t fg, uint32_t bg, uint32_t a)
{
    uint32_t inv = 255 - a;
    uint32_t r = (((fg >> 16) & 0xFF) * a +
                  ((bg >> 16) & 0xFF) * inv) / 255;
    uint32_t g = (((fg >> 8) & 0xFF) * a +
                  ((bg >> 8) & 0xFF) * inv) / 255;
    uint32_t b = ((fg & 0xFF) * a + (bg & 0xFF) * inv) / 255;
    return 0xFF000000 | (r << 16) | (g << 8) | b;
}

void fb_draw_char(int x, int y, char c, uint32_t fg, uint32_t bg)
{
    if (!fb_available || clip_w <= 0 || clip_h <= 0) return;

    uint8_t idx = (uint8_t)c;
    if (idx >= FONT_CHARS) idx = 0;

    int ui = (idx >= 32 && idx <= 126);
    const uint8_t *glyph = ui ? &fb_font_fixed[idx - 32][0][0]
                              : fb_font_data[idx];
    uint32_t stride = fb.pitch >> 2;

    int x0 = 0, x1 = FONT_WIDTH, y0 = 0, y1 = FONT_HEIGHT;
    if (x < clip_x) x0 = clip_x - x;
    if (y < clip_y) y0 = clip_y - y;
    if (x + FONT_WIDTH > clip_x + clip_w) x1 = clip_x + clip_w - x;
    if (y + FONT_HEIGHT > clip_y + clip_h) y1 = clip_y + clip_h - y;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > FONT_WIDTH) x1 = FONT_WIDTH;
    if (y1 > FONT_HEIGHT) y1 = FONT_HEIGHT;
    if (x0 >= x1 || y0 >= y1) return;

    for (int dy = y0; dy < y1; dy++) {
        int py = y + dy;
        if (py < 0 || py >= (int)fb.height) continue;

        const uint8_t *row = ui ? (glyph + dy * FONT_WIDTH) : NULL;
        uint8_t bits = ui ? 0 : glyph[dy];
        uint32_t *line = &fb.back_buffer[py * stride + x];
        for (int dx = x0; dx < x1; dx++) {
            int px = x + dx;
            if (px < 0 || px >= (int)fb.width) continue;
            if (!ui) {
                line[dx] = (bits & (0x80 >> dx)) ? fg : bg;
            } else {
                uint32_t a = row[dx];
                if (a == 0)
                    line[dx] = bg;
                else if (a == 255)
                    line[dx] = fg;
                else
                    line[dx] = fb_blend_rgb(fg, bg, a);
            }
        }
    }
    fb_dirty_mark(x, y, FONT_WIDTH, FONT_HEIGHT);
}

static void fb_draw_prop_glyph(int x, int y, const uint8_t *cell,
                               uint32_t fg)
{
    uint32_t stride = fb.pitch >> 2;

    for (int dy = 0; dy < FONT_HEIGHT; dy++) {
        int py = y + dy;
        if (py < 0 || py >= (int)fb.height) continue;
        if (py < clip_y || py >= clip_y + clip_h) continue;

        const uint8_t *row = cell + dy * 20;
        for (int dx = 0; dx < 20; dx++) {
            uint32_t a = row[dx];
            if (!a) continue;

            int px = x + dx;
            if (px < 0 || px >= (int)fb.width) continue;
            if (px < clip_x || px >= clip_x + clip_w) continue;

            uint32_t *p = &fb.back_buffer[py * stride + px];
            *p = (a == 255) ? fg : fb_blend_rgb(fg, *p, a);
        }
    }
}

int fb_text_width(const char *str)
{
    int max = 0, line = 0;
    while (*str) {
        unsigned char c = (unsigned char)*str;
        if (c == '\n') {
            if (line > max) max = line;
            line = 0;
        } else if (c >= 32 && c <= 126) {
            line += fb_font_advance[c - 32];
        } else {
            line += FONT_WIDTH;
        }
        str++;
    }
    return line > max ? line : max;
}

int fb_text_width_n(const char *str, int count)
{
    int w = 0;
    for (int i = 0; i < count && str[i]; i++) {
        unsigned char c = (unsigned char)str[i];
        if (c >= 32 && c <= 126)
            w += fb_font_advance[c - 32];
        else
            w += FONT_WIDTH;
    }
    return w;
}

void fb_draw_string(int x, int y, const char *str, uint32_t fg, uint32_t bg)
{
    if (!fb_available) return;

    const char *scan = str;
    int line_w = 0;
    int fill_y = y;
    while (*scan) {
        if (*scan == '\n') {
            if (line_w > 0)
                fb_fill_rect(x, fill_y, line_w, FONT_HEIGHT, bg);
            fill_y += FONT_HEIGHT;
            line_w = 0;
        } else if ((unsigned char)*scan >= 32 && (unsigned char)*scan <= 126) {
            line_w += fb_font_advance[(unsigned char)*scan - 32];
        } else {
            line_w += FONT_WIDTH;
        }
        scan++;
    }
    if (line_w > 0)
        fb_fill_rect(x, fill_y, line_w, FONT_HEIGHT, bg);

    int cx = x;
    while (*str) {
        unsigned char c = (unsigned char)*str;
        if (c == '\n') {
            cx = x;
            y += FONT_HEIGHT;
        } else if (c >= 32 && c <= 126) {
            fb_draw_prop_glyph(cx - 5, y, &fb_font_prop[c - 32][0][0], fg);
            cx += fb_font_advance[c - 32];
        } else {
            fb_draw_char(cx, y, (char)c, fg, bg);
            cx += FONT_WIDTH;
        }
        str++;
    }
}



static void fb_console_scroll(void)
{
    if (!fb_available) return;


    if (fb_scrollback) {
        memcpy(fb_scrollback[fb_sb_write], fb_screen[0],
               fb.text_cols * sizeof(fb_cell_t));
        fb_sb_write = (fb_sb_write + 1) % FB_SCROLLBACK_LINES;
        if (fb_sb_count < FB_SCROLLBACK_LINES)
            fb_sb_count++;
    }


    for (uint32_t r = 0; r < fb.text_rows - 1; r++)
        memcpy(fb_screen[r], fb_screen[r + 1],
               fb.text_cols * sizeof(fb_cell_t));


    for (uint32_t c = 0; c < fb.text_cols; c++) {
        fb_screen[fb.text_rows - 1][c].ch = ' ';
        fb_screen[fb.text_rows - 1][c].fg = fb.fg_color;
        fb_screen[fb.text_rows - 1][c].bg = fb.bg_color;
    }


    uint32_t row_bytes = fb.pitch * FONT_HEIGHT;
    uint32_t total_text_bytes = fb.pitch * (fb.text_rows * FONT_HEIGHT);

    uint8_t *buf = (uint8_t *)fb.back_buffer;
    memmove(buf, buf + row_bytes, total_text_bytes - row_bytes);


    uint32_t last_row_y = (fb.text_rows - 1) * FONT_HEIGHT;
    fb_fill_rect(0, last_row_y, fb.width, FONT_HEIGHT, fb.bg_color);
    fb_dirty_mark_full();
}

static void fb_console_draw_cursor(uint32_t color)
{
    if (!fb_available || !fb.cursor_visible) return;

    int x = fb.cursor_x * FB_FONT_WIDTH;
    int y = fb.cursor_y * FB_FONT_HEIGHT + FB_FONT_HEIGHT - 2;


    fb_draw_hline(x, y, FB_FONT_WIDTH, color);
    fb_draw_hline(x, y + 1, FB_FONT_WIDTH, color);
}

void fb_console_init(void)
{
    if (!fb_available) return;

    fb.cursor_x = 0;
    fb.cursor_y = 0;
    fb.fg_color = FB_TERM_FG;
    fb.bg_color = FB_TERM_BG;
    fb.cursor_visible = 1;

    fb_clear(fb.bg_color);
    fb_swap_buffers();
}

void fb_console_clear(void)
{
    if (!fb_available) return;

    fb.cursor_x = 0;
    fb.cursor_y = 0;
    fb_sb_offset = 0;


    for (uint32_t r = 0; r < fb.text_rows; r++) {
        for (uint32_t c = 0; c < fb.text_cols; c++) {
            fb_screen[r][c].ch = ' ';
            fb_screen[r][c].fg = fb.fg_color;
            fb_screen[r][c].bg = fb.bg_color;
        }
    }

    fb_clear(fb.bg_color);
    fb_swap_buffers();
}

static void fb_console_redraw(void)
{
    if (!fb_available) return;

    fb_clear(fb.bg_color);
    for (uint32_t r = 0; r < fb.text_rows; r++) {
        for (uint32_t c = 0; c < fb.text_cols; c++) {
            fb_cell_t *cell = &fb_screen[r][c];
            if (cell->ch > ' ')
                fb_draw_char(c * FB_FONT_WIDTH, r * FB_FONT_HEIGHT,
                             cell->ch, cell->fg, cell->bg);
        }
    }
    fb_console_draw_cursor(FB_TERM_CURSOR);
    fb_swap_buffers();
}

extern void (*capture_callback)(char);
extern void (*capture_color_callback)(uint32_t fg, uint32_t bg);

void fb_console_set_capture(void (*fn)(char))
{
    capture_callback = fn;
}

void fb_console_clear_capture(void)
{
    capture_callback = NULL;
}

void fb_console_set_color_capture(void (*fn)(uint32_t, uint32_t))
{
    capture_color_callback = fn;
}

void fb_console_clear_color_capture(void)
{
    capture_color_callback = NULL;
}

static int fb_color_to_ansi_fg(uint32_t color)
{
    if (color == FB_TERM_FG)      return 0;
    if (color == FB_TERM_RED)     return 31;
    if (color == FB_TERM_GREEN)   return 32;
    if (color == FB_TERM_YELLOW)  return 33;
    if (color == FB_TERM_BLUE)    return 34;
    if (color == FB_TERM_MAGENTA) return 35;
    if (color == FB_TERM_CYAN)    return 36;
    if (color == FB_RGB(210, 210, 210)) return 37;
    return -1;
}

static void capture_emit_ansi_num(int n)
{
    if (n >= 100) { capture_callback('0' + n / 100); n %= 100; capture_callback('0' + n / 10); n %= 10; }
    else if (n >= 10) { capture_callback('0' + n / 10); n %= 10; }
    capture_callback('0' + n);
}

void fb_console_putchar(char c)
{
    if (capture_callback) {
        capture_callback(c);
        return;
    }
    if (!fb_available) return;


    if (fb_sb_offset > 0) {
        fb_sb_offset = 0;
        fb_console_redraw();
    }


    fb_console_draw_cursor(fb.bg_color);

    if (c == '\n') {
        fb.cursor_x = 0;
        fb.cursor_y++;
    } else if (c == '\r') {
        fb.cursor_x = 0;
    } else if (c == '\t') {
        fb.cursor_x = (fb.cursor_x + 8) & ~7;
        if (fb.cursor_x >= fb.text_cols) {
            fb.cursor_x = 0;
            fb.cursor_y++;
        }
    } else if (c == '\b') {
        if (fb.cursor_x > 0) {
            fb.cursor_x--;
            fb_screen[fb.cursor_y][fb.cursor_x].ch = ' ';
            fb_screen[fb.cursor_y][fb.cursor_x].fg = fb.fg_color;
            fb_screen[fb.cursor_y][fb.cursor_x].bg = fb.bg_color;
            fb_draw_char(fb.cursor_x * FB_FONT_WIDTH,
                         fb.cursor_y * FB_FONT_HEIGHT,
                         ' ', fb.fg_color, fb.bg_color);
        }
    } else {
        fb_screen[fb.cursor_y][fb.cursor_x].ch = c;
        fb_screen[fb.cursor_y][fb.cursor_x].fg = fb.fg_color;
        fb_screen[fb.cursor_y][fb.cursor_x].bg = fb.bg_color;
        fb_draw_char(fb.cursor_x * FB_FONT_WIDTH,
                     fb.cursor_y * FB_FONT_HEIGHT,
                     c, fb.fg_color, fb.bg_color);
        fb.cursor_x++;
    }


    if (fb.cursor_x >= fb.text_cols) {
        fb.cursor_x = 0;
        fb.cursor_y++;
    }


    while (fb.cursor_y >= fb.text_rows) {
        fb_console_scroll();
        fb.cursor_y--;
    }


    fb_console_draw_cursor(FB_TERM_CURSOR);


    fb_dirty = 1;
}

void fb_console_puts(const char *str)
{
    if (capture_callback) {
        while (*str) capture_callback(*str++);
        return;
    }
    if (!fb_available) return;


    if (fb_sb_offset > 0) {
        fb_sb_offset = 0;
        fb_console_redraw();
    }


    fb_console_draw_cursor(fb.bg_color);

    while (*str) {
        char c = *str++;

        if (c == '\n') {
            fb.cursor_x = 0;
            fb.cursor_y++;
        } else if (c == '\r') {
            fb.cursor_x = 0;
        } else if (c == '\t') {
            fb.cursor_x = (fb.cursor_x + 8) & ~7;
            if (fb.cursor_x >= fb.text_cols) {
                fb.cursor_x = 0;
                fb.cursor_y++;
            }
        } else if (c == '\b') {
            if (fb.cursor_x > 0) {
                fb.cursor_x--;
                fb_screen[fb.cursor_y][fb.cursor_x].ch = ' ';
                fb_screen[fb.cursor_y][fb.cursor_x].fg = fb.fg_color;
                fb_screen[fb.cursor_y][fb.cursor_x].bg = fb.bg_color;
                fb_draw_char(fb.cursor_x * FB_FONT_WIDTH,
                             fb.cursor_y * FB_FONT_HEIGHT,
                             ' ', fb.fg_color, fb.bg_color);
            }
        } else {
            fb_screen[fb.cursor_y][fb.cursor_x].ch = c;
            fb_screen[fb.cursor_y][fb.cursor_x].fg = fb.fg_color;
            fb_screen[fb.cursor_y][fb.cursor_x].bg = fb.bg_color;
            fb_draw_char(fb.cursor_x * FB_FONT_WIDTH,
                         fb.cursor_y * FB_FONT_HEIGHT,
                         c, fb.fg_color, fb.bg_color);
            fb.cursor_x++;
        }

        if (fb.cursor_x >= fb.text_cols) {
            fb.cursor_x = 0;
            fb.cursor_y++;
        }

        while (fb.cursor_y >= fb.text_rows) {
            fb_console_scroll();
            fb.cursor_y--;
        }
    }


    fb_console_draw_cursor(FB_TERM_CURSOR);


    fb_swap_buffers();
}

void fb_console_set_color(uint32_t fg, uint32_t bg)
{
    if (capture_color_callback) {
        capture_color_callback(fg, bg);
        return;
    }

    fb.fg_color = fg;
    fb.bg_color = bg;

    if (capture_callback) {
        int ansi_fg = fb_color_to_ansi_fg(fg);
        if (ansi_fg >= 0) {
            capture_callback('\033');
            capture_callback('[');
            capture_emit_ansi_num(ansi_fg);
            capture_callback('m');
        }
    }
}

void fb_console_put_dec(uint32_t num)
{
    if (num == 0) {
        fb_console_putchar('0');
        return;
    }

    char buf[12];
    int i = 0;

    while (num > 0) {
        buf[i++] = '0' + (num % 10);
        num /= 10;
    }

    while (--i >= 0) {
        fb_console_putchar(buf[i]);
    }
}

void fb_console_put_hex(uint32_t num)
{
    fb_console_puts("0x");
    for (int i = 28; i >= 0; i -= 4) {
        uint8_t nibble = (num >> i) & 0xF;
        fb_console_putchar(nibble < 10 ? '0' + nibble : 'A' + nibble - 10);
    }
}

void fb_console_puts_ok(void)
{
    uint32_t saved_fg = fb.fg_color;
    fb.fg_color = FB_TERM_GREEN;
    fb_console_puts("OK");
    fb.fg_color = saved_fg;
}

void fb_console_puts_fail(void)
{
    uint32_t saved_fg = fb.fg_color;
    fb.fg_color = FB_TERM_RED;
    fb_console_puts("FAILED");
    fb.fg_color = saved_fg;
}

uint32_t fb_console_get_cols(void)
{
    return fb.text_cols;
}

uint32_t fb_console_get_rows(void)
{
    return fb.text_rows;
}

void fb_console_begin_batch(void)
{
    fb_swap_deferred++;
}

void fb_console_end_batch(void)
{
    if (fb_swap_deferred > 0)
        fb_swap_deferred--;
    if (fb_swap_deferred == 0 && fb_available)
        fb_swap_buffers();
}

uint32_t fb_console_get_cursor_x(void)
{
    return fb.cursor_x;
}

uint32_t fb_console_get_cursor_y(void)
{
    return fb.cursor_y;
}

void fb_console_set_cursor_pos(uint32_t x, uint32_t y)
{
    if (!fb_available) return;
    if (x >= fb.text_cols) x = fb.text_cols - 1;
    if (y >= fb.text_rows) y = fb.text_rows - 1;

    fb_console_draw_cursor(fb.bg_color);
    fb.cursor_x = x;
    fb.cursor_y = y;
    fb_console_draw_cursor(FB_TERM_CURSOR);
    fb_dirty = 1;
}

static uint32_t hl_r0 = 0, hl_c0 = 0, hl_r1 = 0, hl_c1 = 0;
static int hl_active = 0;

static void hl_draw_cell(uint32_t row, uint32_t col, int inverted)
{
    fb_cell_t *cell = &fb_screen[row][col];
    char ch = (cell->ch > ' ') ? cell->ch : ' ';
    if (inverted)
        fb_draw_char(col * FB_FONT_WIDTH, row * FB_FONT_HEIGHT, ch, FB_TERM_BG, FB_TERM_FG);
    else
        fb_draw_char(col * FB_FONT_WIDTH, row * FB_FONT_HEIGHT, ch, cell->fg, cell->bg);
}

void fb_console_highlight(uint32_t r0, uint32_t c0, uint32_t r1, uint32_t c1)
{
    if (!fb_available) return;

    if (r0 > r1 || (r0 == r1 && c0 > c1)) {
        uint32_t tr = r0, tc = c0;
        r0 = r1; c0 = c1;
        r1 = tr; c1 = tc;
    }
    if (r0 >= fb.text_rows) r0 = fb.text_rows - 1;
    if (r1 >= fb.text_rows) r1 = fb.text_rows - 1;
    if (c0 >= fb.text_cols) c0 = fb.text_cols - 1;
    if (c1 >= fb.text_cols) c1 = fb.text_cols - 1;

    if (hl_active) {
        fb_console_clear_highlight();
    }

    hl_r0 = r0; hl_c0 = c0;
    hl_r1 = r1; hl_c1 = c1;
    hl_active = 1;

    if (r0 == r1) {
        for (uint32_t c = c0; c <= c1; c++)
            hl_draw_cell(r0, c, 1);
        fb_dirty_mark(c0 * FB_FONT_WIDTH, r0 * FB_FONT_HEIGHT,
                      (c1 - c0 + 1) * FB_FONT_WIDTH, FB_FONT_HEIGHT);
    } else {
        for (uint32_t c = c0; c < fb.text_cols; c++)
            hl_draw_cell(r0, c, 1);
        for (uint32_t r = r0 + 1; r < r1; r++)
            for (uint32_t c = 0; c < fb.text_cols; c++)
                hl_draw_cell(r, c, 1);
        for (uint32_t c = 0; c <= c1; c++)
            hl_draw_cell(r1, c, 1);
        fb_dirty_mark(0, r0 * FB_FONT_HEIGHT,
                      fb.text_cols * FB_FONT_WIDTH, (r1 - r0 + 1) * FB_FONT_HEIGHT);
    }
    fb_dirty = 1;
}

void fb_console_clear_highlight(void)
{
    if (!fb_available || !hl_active) return;

    if (hl_r0 == hl_r1) {
        for (uint32_t c = hl_c0; c <= hl_c1; c++)
            hl_draw_cell(hl_r0, c, 0);
        fb_dirty_mark(hl_c0 * FB_FONT_WIDTH, hl_r0 * FB_FONT_HEIGHT,
                      (hl_c1 - hl_c0 + 1) * FB_FONT_WIDTH, FB_FONT_HEIGHT);
    } else {
        for (uint32_t c = hl_c0; c < fb.text_cols; c++)
            hl_draw_cell(hl_r0, c, 0);
        for (uint32_t r = hl_r0 + 1; r < hl_r1; r++)
            for (uint32_t c = 0; c < fb.text_cols; c++)
                hl_draw_cell(r, c, 0);
        for (uint32_t c = 0; c <= hl_c1; c++)
            hl_draw_cell(hl_r1, c, 0);
        fb_dirty_mark(0, hl_r0 * FB_FONT_HEIGHT,
                      fb.text_cols * FB_FONT_WIDTH, (hl_r1 - hl_r0 + 1) * FB_FONT_HEIGHT);
    }
    fb_dirty = 1;
    hl_active = 0;
}

char fb_console_get_char(uint32_t row, uint32_t col)
{
    if (!fb_available || row >= fb.text_rows || col >= fb.text_cols)
        return ' ';
    char ch = fb_screen[row][col].ch;
    return (ch >= 32 && ch < 127) ? ch : ' ';
}

static void fb_console_render_scrollback(void)
{
    if (!fb_available) return;

    fb_clear(fb.bg_color);

    /* The view is a window of text_rows lines.
     * Total logical lines = sb_count (scrollback) + text_rows (live screen).
     * The live view shows the last text_rows lines (offset 0).
     * sb_offset=N means we shift the window up by N lines.
     *
     * For each screen row r (0..text_rows-1), the logical line is:
     *   logical = (sb_count + text_rows - 1) - sb_offset - (text_rows - 1 - r)
     *           = sb_count - sb_offset + r
     *
     * If logical < sb_count  -> it's scrollback line #logical
     * If logical >= sb_count -> it's live screen row (logical - sb_count)
     */


    for (uint32_t r = 0; r < fb.text_rows; r++) {
        int logical = (int)fb_sb_count - (int)fb_sb_offset + (int)r;

        if (logical < 0) {

            continue;
        } else if (logical < (int)fb_sb_count) {

            int idx = ((int)fb_sb_write - (int)fb_sb_count + logical + FB_SCROLLBACK_LINES) % FB_SCROLLBACK_LINES;
            for (uint32_t c = 0; c < fb.text_cols; c++) {
                fb_cell_t *cell = &fb_scrollback[idx][c];
                if (cell->ch > ' ')
                    fb_draw_char(c * FB_FONT_WIDTH, r * FB_FONT_HEIGHT,
                                 cell->ch, cell->fg, cell->bg);
            }
        } else {

            int screen_row = logical - (int)fb_sb_count;
            if (screen_row >= 0 && screen_row < (int)fb.text_rows) {
                for (uint32_t c = 0; c < fb.text_cols; c++) {
                    fb_cell_t *cell = &fb_screen[screen_row][c];
                    if (cell->ch > ' ')
                        fb_draw_char(c * FB_FONT_WIDTH, r * FB_FONT_HEIGHT,
                                     cell->ch, cell->fg, cell->bg);
                }
            }
        }
    }


    if (fb_sb_offset > 0) {
        const char *ind = "[SCROLL]";
        int x = ((int)fb.text_cols - 8) * FB_FONT_WIDTH;
        while (*ind) {
            fb_draw_char(x, 0, *ind, FB_TERM_YELLOW, FB_TERM_BG);
            x += FB_FONT_WIDTH;
            ind++;
        }
    }

    fb_swap_buffers();
}

void fb_console_scroll_up(uint32_t lines)
{
    if (!fb_available || fb_sb_count == 0) return;

    fb_sb_offset += lines;
    if (fb_sb_offset > fb_sb_count)
        fb_sb_offset = fb_sb_count;

    fb_console_render_scrollback();
}

void fb_console_scroll_down(uint32_t lines)
{
    if (!fb_available || fb_sb_offset == 0) return;

    if (lines >= fb_sb_offset) {
        fb_sb_offset = 0;
        fb_console_redraw();
        return;
    }

    fb_sb_offset -= lines;
    fb_console_render_scrollback();
}

int fb_console_is_scrolled(void)
{
    return fb_sb_offset > 0;
}

void fb_console_scroll_reset(void)
{
    if (fb_sb_offset > 0) {
        fb_sb_offset = 0;
        fb_console_redraw();
    }
}
