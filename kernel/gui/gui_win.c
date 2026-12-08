#include <gui/gui.h>
#include <gui/gui_internal.h>
#include <drivers/framebuffer.h>
#include <drivers/fb_font.h>
#include <kernel/process.h>
#include <drivers/serial.h>
#include <mm/heap.h>
#include <string.h>

#define GUI_USER_QUEUE_CAP 128
#define GUI_USER_MAX_SURFACE_W 1024
#define GUI_USER_MAX_SURFACE_H 768

typedef struct {
    uint32_t owner_pid;
    uint32_t *surface;
    int surface_w, surface_h;
    int updating;
    int head, tail;
    gui_app_event_t events[GUI_USER_QUEUE_CAP];
} gui_user_win_t;

static gui_user_win_t gui_user_win[GUI_MAX_WINDOWS];

static int gui_user_owned(uint32_t pid, int win)
{
    if (win < 0 || win >= GUI_MAX_WINDOWS) return 0;
    if (gui_user_win[win].owner_pid == 0) return 0;
    if (gui_user_win[win].owner_pid != pid) return 0;
    if (gui_windows[win].id == -1) return 0;
    return 1;
}

static void gui_user_push(gui_user_win_t *uw, int type, int a, int b, int c, int d)
{
    int next = (uw->tail + 1) % GUI_USER_QUEUE_CAP;
    if (next == uw->head) {
        uw->head = (uw->head + 1) % GUI_USER_QUEUE_CAP;
    }
    uw->events[uw->tail].type = type;
    uw->events[uw->tail].a = a;
    uw->events[uw->tail].b = b;
    uw->events[uw->tail].c = c;
    uw->events[uw->tail].d = d;
    uw->tail = next;
}

static void gui_user_paint(int win_id, int cx, int cy, int cw, int ch)
{
    gui_user_win_t *uw = &gui_user_win[win_id];
    if (!uw->surface || uw->surface_w <= 0 || uw->surface_h <= 0) return;
    if (cw <= 0 || ch <= 0) return;

    framebuffer_t *fb = fb_get_info();
    if (!fb || !fb->back_buffer) return;
    uint32_t ppx = fb->pitch >> 2;
    uint32_t *dst = fb->back_buffer;

    /* Clip the destination to the screen before touching memory.  Without
     * this a window dragged partly off-screen corrupted the heap next to
     * the framebuffer back buffer. */
    int x0 = cx, y0 = cy, x1 = cx + cw, y1 = cy + ch;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > (int)fb->width) x1 = (int)fb->width;
    if (y1 > (int)fb->height) y1 = (int)fb->height;

    int gx, gy, gw, gh;
    fb_get_clip(&gx, &gy, &gw, &gh);
    if (x0 < gx) x0 = gx;
    if (y0 < gy) y0 = gy;
    if (x1 > gx + gw) x1 = gx + gw;
    if (y1 > gy + gh) y1 = gy + gh;
    if (x0 >= x1 || y0 >= y1) return;

    for (int dy = y0; dy < y1; dy++) {
        int sy = ((dy - cy) * uw->surface_h) / ch;
        if (sy < 0) sy = 0;
        if (sy >= uw->surface_h) sy = uw->surface_h - 1;
        const uint32_t *srow = uw->surface + (uint32_t)sy * (uint32_t)uw->surface_w;
        uint32_t *drow = dst + (uint32_t)dy * ppx;

        if (cw == uw->surface_w) {
            memcpy(&drow[x0], &srow[x0 - cx], (uint32_t)(x1 - x0) * 4);
        } else {
            for (int dx = x0; dx < x1; dx++) {
                int sx = ((dx - cx) * uw->surface_w) / cw;
                if (sx < 0) sx = 0;
                if (sx >= uw->surface_w) sx = uw->surface_w - 1;
                drow[dx] = srow[sx];
            }
        }
    }
}

static void gui_user_key(int win_id, key_event_t *ev)
{
    gui_user_win_t *uw = &gui_user_win[win_id];
    if (uw->owner_pid == 0) return;
    gui_user_push(uw, 1, ev->pressed, ev->scancode, ev->ascii, ev->extended);
    gui_needs_redraw = 1;
}

static void gui_user_mouse(int win_id, int type, int x, int y, int btn)
{
    gui_user_win_t *uw = &gui_user_win[win_id];
    if (uw->owner_pid == 0) return;
    gui_user_push(uw, 2, type, x, y, btn);
    gui_needs_redraw = 1;
}

static void gui_user_destroy(int win_id)
{
    gui_user_win_t *uw = &gui_user_win[win_id];
    if (uw->surface) {
        kfree(uw->surface);
        uw->surface = NULL;
    }
    uw->surface_w = 0;
    uw->surface_h = 0;
    uw->owner_pid = 0;
    uw->updating = 0;
    uw->head = uw->tail = 0;
}

int gui_win_create(uint32_t pid, const char *title, int x, int y, int sw, int sh)
{
    if (pid == 0) return -1;
    if (gui_running == 0) return -1;
    if (sw < 16 || sw > GUI_USER_MAX_SURFACE_W) return -1;
    if (sh < 16 || sh > GUI_USER_MAX_SURFACE_H) return -1;

    int slot = -1;
    for (int i = 0; i < GUI_MAX_WINDOWS; i++) {
        if (gui_user_win[i].owner_pid == 0 && gui_windows[i].id == -1) {
            slot = i;
            break;
        }
    }
    if (slot < 0) return -1;

    uint32_t *surface = (uint32_t *)kmalloc((uint32_t)sw * (uint32_t)sh * 4);
    if (!surface) return -1;
    memset(surface, 0, (uint32_t)sw * (uint32_t)sh * 4);

    int win = gui_create_window(title, x, y,
                                sw + 2 * GUI_BORDER_WIDTH,
                                sh + GUI_TITLEBAR_HEIGHT + GUI_BORDER_WIDTH,
                                WIN_FLAG_CLOSABLE | WIN_FLAG_RESIZABLE |
                                WIN_FLAG_NOFILTER);
    if (win < 0) {
        kfree(surface);
        return -1;
    }

    if (win != slot) {
        kfree(surface);
        gui_destroy_window_immediate(win);
        return -1;
    }

    gui_user_win[win].owner_pid = pid;
    gui_user_win[win].surface = surface;
    gui_user_win[win].surface_w = sw;
    gui_user_win[win].surface_h = sh;
    gui_user_win[win].head = gui_user_win[win].tail = 0;

    gui_window_t *gw = gui_get_window(win);
    gw->on_paint = gui_user_paint;
    gw->on_key = gui_user_key;
    gw->on_mouse = gui_user_mouse;
    gw->on_destroy = gui_user_destroy;

    serial_printf("[GUI-WIN] pid %u created window %d (%dx%d)\n",
                  pid, win, sw, sh);
    return win;
}

int gui_win_blit(uint32_t pid, int win, const uint8_t *src, int sw, int sh)
{
    if (!gui_user_owned(pid, win)) return -1;
    gui_user_win_t *uw = &gui_user_win[win];
    if (sw != uw->surface_w || sh != uw->surface_h) return -22;
    memcpy(uw->surface, src, (uint32_t)sw * (uint32_t)sh * 4);
    gui_user_dirty_win = win;
    return 0;
}

int gui_win_begin(uint32_t pid, int win)
{
    if (!gui_user_owned(pid, win)) return -1;
    gui_user_win[win].updating = 1;
    return 0;
}

int gui_win_end(uint32_t pid, int win)
{
    if (!gui_user_owned(pid, win)) return -1;
    gui_user_win[win].updating = 0;
    gui_user_dirty_win = win;
    return 0;
}

int gui_win_any_updating(void)
{
    for (int i = 0; i < GUI_MAX_WINDOWS; i++)
        if (gui_user_win[i].owner_pid && gui_user_win[i].updating)
            return 1;
    return 0;
}

int gui_win_fill(uint32_t pid, int win, int x, int y, int w, int h,
                 uint32_t color)
{
    if (!gui_user_owned(pid, win)) return -1;
    gui_user_win_t *uw = &gui_user_win[win];
    if (w <= 0 || h <= 0) return 0;

    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > uw->surface_w) w = uw->surface_w - x;
    if (y + h > uw->surface_h) h = uw->surface_h - y;
    if (w <= 0 || h <= 0) return 0;

    for (int row = 0; row < h; row++) {
        uint32_t *dst = &uw->surface[(uint32_t)(y + row) * (uint32_t)uw->surface_w + (uint32_t)x];
        for (int col = 0; col < w; col++) dst[col] = color;
    }
    if (!uw->updating) gui_user_dirty_win = win;
    return 0;
}

int gui_win_text(uint32_t pid, int win, int x, int y, const char *str,
                 uint32_t fg, uint32_t bg)
{
    if (!gui_user_owned(pid, win) || !str) return -1;
    gui_user_win_t *uw = &gui_user_win[win];

    int cx = x;
    while (*str) {
        unsigned char c = (unsigned char)*str++;
        if (c == '\n') { cx = x; y += FONT_HEIGHT; continue; }
        if (c == '\r') { cx = x; continue; }

        if (cx >= 0 && cx + FONT_WIDTH <= uw->surface_w &&
            y >= 0 && y + FONT_HEIGHT <= uw->surface_h) {
            const uint8_t *glyph = fb_font_data[c < FONT_CHARS ? c : 0];
            for (int dy = 0; dy < FONT_HEIGHT; dy++) {
                uint32_t *dst = &uw->surface[(uint32_t)(y + dy) * (uint32_t)uw->surface_w + (uint32_t)cx];
                uint8_t bits = glyph[dy];
                for (int dx = 0; dx < FONT_WIDTH; dx++)
                    dst[dx] = (bits & (0x80 >> dx)) ? fg : bg;
            }
        }
        cx += FONT_WIDTH;
    }
    if (!uw->updating) gui_user_dirty_win = win;
    return 0;
}

int gui_win_get_event(uint32_t pid, int win, gui_app_event_t *out)
{
    if (!gui_user_owned(pid, win)) return -1;
    gui_user_win_t *uw = &gui_user_win[win];
    if (uw->head == uw->tail) return 0;
    *out = uw->events[uw->head];
    uw->head = (uw->head + 1) % GUI_USER_QUEUE_CAP;
    return (int)out->type;
}

void gui_win_destroy(uint32_t pid, int win)
{
    if (!gui_user_owned(pid, win)) return;
    gui_destroy_window_immediate(win);
}

int gui_win_set_title(uint32_t pid, int win, const char *title)
{
    if (!gui_user_owned(pid, win)) return -1;
    gui_set_title(win, title);
    return 0;
}

int gui_win_focus(uint32_t pid, int win)
{
    if (!gui_user_owned(pid, win)) return -1;
    gui_focus_window(win);
    return 0;
}

void gui_win_reset_all(void)
{
    for (int i = 0; i < GUI_MAX_WINDOWS; i++) {
        if (gui_user_win[i].surface)
            kfree(gui_user_win[i].surface);
        memset(&gui_user_win[i], 0, sizeof(gui_user_win[i]));
    }
}

void gui_win_cleanup_pid(uint32_t pid)
{
    if (pid == 0) return;
    for (int i = 0; i < GUI_MAX_WINDOWS; i++) {
        if (gui_user_win[i].owner_pid == pid && gui_windows[i].id != -1)
            gui_destroy_window_immediate(i);
    }
}
