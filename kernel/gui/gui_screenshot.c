/* Desktop screenshot support
 *
 * PrintScreen captures the current composited back buffer and writes a
 * 24-bit BMP into /home/user/PICTURES.  The framebuffer is XRGB; BMP stores
 * rows bottom-up as BGR.
 */

#include <gui/gui.h>
#include <gui/gui_internal.h>
#include <drivers/framebuffer.h>
#include <drivers/serial.h>
#include <fs/vfs.h>
#include <mm/heap.h>
#include <string.h>

static void put16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xFF);
    p[1] = (uint8_t)(v >> 8);
}

static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFF);
    p[1] = (uint8_t)((v >> 8) & 0xFF);
    p[2] = (uint8_t)((v >> 16) & 0xFF);
    p[3] = (uint8_t)((v >> 24) & 0xFF);
}

static const char *shot_location = "PICTURES/";

static vfs_node_t *make_dir(vfs_node_t *parent, const char *name)
{
    vfs_node_t *dir = vfs_finddir(parent, name);
    if (!dir) {
        if (vfs_create(parent, name, VFS_DIRECTORY) == 0)
            dir = vfs_finddir(parent, name);
    }
    return dir;
}

static vfs_node_t *screenshot_dir(void)
{
    vfs_node_t *hdb = vfs_lookup("/disks/hdb");
    if (hdb) {
        vfs_node_t *shots = make_dir(hdb, "SHOTS");
        if (shots) {
            shot_location = "SHOTS/";
            return shots;
        }
    }

    vfs_node_t *home = vfs_lookup("/home/user");
    if (home) {
        vfs_node_t *pics = make_dir(home, "PICTURES");
        if (pics) {
            shot_location = "PICTURES/";
            return pics;
        }
    }

    shot_location = "";
    return vfs_lookup("/disks/hda");
}

static void make_name(int n, char *name)
{
    name[0] = 'S';
    name[1] = 'H';
    name[2] = 'O';
    name[3] = 'T';
    name[4] = (char)('0' + (n / 1000) % 10);
    name[5] = (char)('0' + (n / 100) % 10);
    name[6] = (char)('0' + (n / 10) % 10);
    name[7] = (char)('0' + n % 10);
    name[8] = '.';
    name[9] = 'B';
    name[10] = 'M';
    name[11] = 'P';
    name[12] = '\0';
}

void gui_take_screenshot(void)
{
    framebuffer_t *fb = fb_get_info();
    if (!fb || !fb->width || !fb->height) return;

    uint32_t *src = fb->back_buffer ? fb->back_buffer : fb->addr;
    if (!src) return;

    uint32_t row_stride = (fb->width * 3 + 3) & ~3u;
    uint32_t pixel_size = row_stride * fb->height;
    uint8_t *pixels = (uint8_t *)kmalloc(pixel_size);
    if (!pixels) {
        gui_notify("Screenshot", "Not enough memory");
        return;
    }

    uint32_t src_pitch = fb->pitch >> 2;
    for (uint32_t y = 0; y < fb->height; y++) {
        uint32_t *row = src + y * src_pitch;
        uint8_t *dst = pixels + (fb->height - 1 - y) * row_stride;
        for (uint32_t x = 0; x < fb->width; x++) {
            uint32_t c = row[x];
            dst[x * 3 + 0] = (uint8_t)(c & 0xFF);
            dst[x * 3 + 1] = (uint8_t)((c >> 8) & 0xFF);
            dst[x * 3 + 2] = (uint8_t)((c >> 16) & 0xFF);
        }
    }

    uint8_t hdr[54];
    memset(hdr, 0, sizeof(hdr));
    hdr[0] = 'B';
    hdr[1] = 'M';
    put32(hdr + 2, 54 + pixel_size);
    put32(hdr + 10, 54);
    put32(hdr + 14, 40);
    put32(hdr + 18, fb->width);
    put32(hdr + 22, fb->height);
    put16(hdr + 26, 1);
    put16(hdr + 28, 24);
    put32(hdr + 34, pixel_size);
    put32(hdr + 38, 2835);
    put32(hdr + 42, 2835);

    vfs_node_t *dir = screenshot_dir();
    if (!dir) {
        kfree(pixels);
        gui_notify("Screenshot", "No writable disk");
        return;
    }

    char name[13];
    vfs_node_t *node = NULL;
    for (int n = 1; n <= 9999; n++) {
        make_name(n, name);
        if (vfs_finddir(dir, name)) continue;
        if (vfs_create(dir, name, VFS_FILE) != 0) break;
        node = vfs_finddir(dir, name);
        break;
    }

    if (!node) {
        kfree(pixels);
        gui_notify("Screenshot", "Could not create file");
        return;
    }

    int ok = 0;
    if (vfs_write(node, 0, sizeof(hdr), hdr) == (int)sizeof(hdr)) {
        uint32_t off = 0;
        while (off < pixel_size) {
            int w = vfs_write(node, 54 + off, pixel_size - off,
                              pixels + off);
            if (w <= 0) break;
            off += (uint32_t)w;
        }
        ok = (off == pixel_size);
    }

    kfree(pixels);

    if (ok) {
        char msg[64] = "Saved ";
        int at = (int)strlen(msg);
        for (int i = 0; shot_location[i] && at < (int)sizeof(msg) - 1; i++)
            msg[at++] = shot_location[i];
        for (int i = 0; name[i] && at < (int)sizeof(msg) - 1; i++)
            msg[at++] = name[i];
        msg[at] = '\0';
        serial_printf("[SHOT] %s\n", msg);
        gui_notify("Screenshot", msg);
    } else {
        gui_notify("Screenshot", "Write failed");
    }
}
