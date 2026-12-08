/* ZurichOS GUI - Wallpaper
 * Loads a BMP image from disk and renders it as the desktop background.
 * Supports 24-bit and 32-bit uncompressed BMP files.
 * The decoded pixel buffer is kept in memory for fast redraws.
 */

#include <gui/gui.h>
#include <gui/gui_internal.h>
#include <gui/gui_settings.h>
#include <fs/vfs.h>
#include <mm/heap.h>
#include <drivers/serial.h>
#include <string.h>


typedef struct __attribute__((packed)) {
    uint16_t type;          
    uint32_t file_size;
    uint16_t reserved1;
    uint16_t reserved2;
    uint32_t pixel_offset;  
} bmp_file_header_t;


typedef struct __attribute__((packed)) {
    uint32_t header_size;
    int32_t  width;
    int32_t  height;        
    uint16_t planes;
    uint16_t bpp;           
    uint32_t compression;
    uint32_t image_size;
    int32_t  x_ppm;
    int32_t  y_ppm;
    uint32_t colors_used;
    uint32_t colors_important;
} bmp_info_header_t;


static uint32_t *wallpaper_pixels = NULL;
static int wp_width = 0;
static int wp_height = 0;

#define READ_CHUNK 4096

int gui_wallpaper_load(const char *path)
{
    
    if (wallpaper_pixels) {
        kfree(wallpaper_pixels);
        wallpaper_pixels = NULL;
        wp_width = wp_height = 0;
    }

    
    vfs_node_t *node = vfs_lookup(path);
    if (!node) {
        serial_puts("[WALLPAPER] File not found: ");
        serial_puts(path);
        serial_puts("\n");
        return -1;
    }

    uint32_t fsize = node->length;
    if (fsize < 54) {
        serial_puts("[WALLPAPER] File too small\n");
        return -1;
    }

    
    uint8_t hdr_buf[54];
    int rd = vfs_read(node, 0, 54, hdr_buf);
    if (rd < 54) {
        serial_puts("[WALLPAPER] Failed to read BMP header\n");
        return -1;
    }

    bmp_file_header_t *fh = (bmp_file_header_t *)hdr_buf;
    bmp_info_header_t *ih = (bmp_info_header_t *)(hdr_buf + 14);

    if (fh->type != 0x4D42) { 
        serial_puts("[WALLPAPER] Not a BMP file\n");
        return -1;
    }

    if (ih->compression != 0) {
        serial_puts("[WALLPAPER] Compressed BMP not supported\n");
        return -1;
    }

    if (ih->bpp != 24 && ih->bpp != 32) {
        serial_puts("[WALLPAPER] Only 24/32-bit BMP supported\n");
        return -1;
    }

    int w = ih->width;
    int h = ih->height;
    int bottom_up = 1;
    if (h < 0) { h = -h; bottom_up = 0; }

    if (w <= 0 || h <= 0 || w > 4096 || h > 4096) {
        serial_puts("[WALLPAPER] Invalid BMP dimensions\n");
        return -1;
    }

    
    int bytes_per_pixel = ih->bpp / 8;
    int row_size = w * bytes_per_pixel;
    int row_padded = (row_size + 3) & ~3;
    uint32_t pixel_offset = fh->pixel_offset;

    
    framebuffer_t *fb = fb_get_info();
    int sw = fb ? (int)fb->width : 1024;
    int sh = fb ? (int)fb->height - GUI_TASKBAR_HEIGHT : 740;
    if (sh < 100) sh = 100;

    
    wallpaper_pixels = (uint32_t *)kmalloc((uint32_t)sw * (uint32_t)sh * 4);
    if (!wallpaper_pixels) {
        serial_puts("[WALLPAPER] Out of memory for pixel buffer\n");
        return -1;
    }

    
    #define WP_CHUNK 65536
    uint8_t *chunk = (uint8_t *)kmalloc(WP_CHUNK);
    if (!chunk) {
        kfree(wallpaper_pixels);
        wallpaper_pixels = NULL;
        serial_puts("[WALLPAPER] Out of memory for chunk buffer\n");
        return -1;
    }

    serial_puts("[WALLPAPER] Reading and scaling...\n");

    uint32_t total_pixel_bytes = (uint32_t)row_padded * (uint32_t)h;
    uint32_t file_pos = pixel_offset;
    uint32_t remaining = total_pixel_bytes;
    uint32_t chunk_offset = 0;  
    uint32_t chunk_valid = 0;   

    
    uint8_t *row_buf = (uint8_t *)kmalloc(row_padded);
    if (!row_buf) {
        kfree(chunk); kfree(wallpaper_pixels);
        wallpaper_pixels = NULL;
        return -1;
    }

    for (int file_row = 0; file_row < h; file_row++) {
        
        int row_filled = 0;
        while (row_filled < row_padded) {
            if (chunk_offset >= chunk_valid) {
                
                uint32_t to_read = remaining < WP_CHUNK ? remaining : WP_CHUNK;
                if (to_read == 0) break;
                int rd3 = vfs_read(node, file_pos, to_read, chunk);
                chunk_valid = (rd3 > 0) ? (uint32_t)rd3 : 0;
                chunk_offset = 0;
                file_pos += chunk_valid;
                remaining -= chunk_valid;
                if (chunk_valid == 0) break;
            }
            uint32_t avail = chunk_valid - chunk_offset;
            uint32_t need = (uint32_t)(row_padded - row_filled);
            uint32_t copy = (avail < need) ? avail : need;
            memcpy(row_buf + row_filled, chunk + chunk_offset, copy);
            row_filled += copy;
            chunk_offset += copy;
        }

        
        int bmp_y = bottom_up ? (h - 1 - file_row) : file_row;

        
        int sy_start = (bmp_y * sh) / h;
        int sy_end = ((bmp_y + 1) * sh) / h;
        if (sy_start < 0) sy_start = 0;
        if (sy_end > sh) sy_end = sh;
        if (sy_start >= sh) continue;

        
        uint32_t *first = &wallpaper_pixels[sy_start * sw];
        for (int sx = 0; sx < sw; sx++) {
            int bmp_x = (sx * w) / sw;
            if (bmp_x >= w) bmp_x = w - 1;
            uint8_t *src = row_buf + bmp_x * bytes_per_pixel;
            first[sx] = FB_RGB(src[2], src[1], src[0]);
        }
        
        for (int sy = sy_start + 1; sy < sy_end; sy++) {
            memcpy(&wallpaper_pixels[sy * sw], first, sw * 4);
        }
    }

    kfree(row_buf);
    kfree(chunk);

    wp_width = sw;
    wp_height = sh;

    serial_puts("[WALLPAPER] Loaded ");
    serial_puts(path);
    serial_puts("\n");

    return 0;
}

void gui_wallpaper_draw(void)
{
    if (!wallpaper_pixels || wp_width <= 0 || wp_height <= 0) return;

    framebuffer_t *fb = fb_get_info();
    if (!fb || !fb->back_buffer) return;

    int cx, cy, cw, ch;
    fb_get_clip(&cx, &cy, &cw, &ch);
    if (cw <= 0 || ch <= 0) return;

    uint32_t *buf = fb->back_buffer;
    uint32_t pitch_px = fb->pitch >> 2;
    int copy_w = wp_width;
    if (copy_w > (int)fb->width) copy_w = (int)fb->width;

    int y0 = cy;
    int y1 = cy + ch;
    if (y0 < 0) y0 = 0;
    if (y1 > wp_height) y1 = wp_height;
    if (y1 > (int)fb->height) y1 = (int)fb->height;

    int x0 = cx;
    int x1 = cx + cw;
    if (x0 < 0) x0 = 0;
    if (x1 > copy_w) x1 = copy_w;
    if (x0 >= x1) return;

    for (int y = y0; y < y1; y++) {
        memcpy(&buf[y * pitch_px + x0],
               &wallpaper_pixels[y * wp_width + x0],
               (uint32_t)(x1 - x0) * 4);
    }
}

int gui_wallpaper_loaded(void)
{
    return wallpaper_pixels != NULL;
}

uint32_t *gui_wallpaper_get_pixels(void)
{
    return wallpaper_pixels;
}

int gui_wallpaper_get_width(void)
{
    return wp_width;
}

int gui_wallpaper_get_height(void)
{
    return wp_height;
}

void gui_wallpaper_generate(void)
{
    if (wallpaper_pixels) {
        kfree(wallpaper_pixels);
        wallpaper_pixels = NULL;
    }

    framebuffer_t *fb = fb_get_info();
    int sw = fb ? (int)fb->width : 1024;
    int sh = fb ? (int)fb->height - GUI_TASKBAR_HEIGHT : 740;
    if (sh < 100) sh = 100;

    wallpaper_pixels = (uint32_t *)kmalloc((uint32_t)sw * (uint32_t)sh * 4);
    if (!wallpaper_pixels) return;

    uint32_t acc = gui_accent_color();
    int ar = (acc >> 16) & 0xFF;
    int ag = (acc >> 8) & 0xFF;
    int ab = acc & 0xFF;

    for (int y = 0; y < sh; y++) {
        uint32_t *row = &wallpaper_pixels[y * sw];
        
        int r0 = 12, g0 = 14, b0 = 30;
        int r1 = 18 + ar / 8, g1 = 18 + ag / 8, b1 = 30 + ab / 8;
        int r = r0 + (r1 - r0) * y / sh;
        int g = g0 + (g1 - g0) * y / sh;
        int b = b0 + (b1 - b0) * y / sh;

        for (int x = 0; x < sw; x++) {
            
            int pattern = ((x + y) / 32) & 1;
            int pr = r + (pattern ? 2 : 0);
            int pg = g + (pattern ? 1 : 0);
            int pb = b + (pattern ? 3 : 0);

            
            int cx = sw / 2, cy = sh / 4;
            int dx = x - cx, dy = y - cy;
            int dist_sq = dx * dx + dy * dy;
            int max_dist = (sw * sw / 4) + (sh * sh / 4);
            if (dist_sq < max_dist) {
                int glow = 30 - (30 * dist_sq / max_dist);
                if (glow > 0) {
                    pr += (ar * glow) / 255;
                    pg += (ag * glow) / 255;
                    pb += (ab * glow) / 255;
                }
            }

            if (pr > 255) pr = 255;
            if (pg > 255) pg = 255;
            if (pb > 255) pb = 255;

            row[x] = FB_RGB(pr, pg, pb);
        }
    }

    wp_width = sw;
    wp_height = sh;
    serial_puts("[WALLPAPER] Generated procedural wallpaper\n");
}
