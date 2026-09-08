#include <gui/gui.h>
#include <gui/gui_internal.h>
#include <drivers/framebuffer.h>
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

    if (cw == uw->surface_w && ch == uw->surface_h) {
        for (int y = 0; y < ch; y++) {
            memcpy(dst + (uint32_t)(cy + y) * ppx + (uint32_t)cx,
                   uw->surface + (uint32_t)y * (uint32_t)uw->surface_w,
                   (uint32_t)cw * 4);
        }
    } else {
        for (int y = 0; y < ch; y++) {
            uint32_t sy = (uint32_t)((y * uw->surface_h) / ch);
            const uint32_t *srow = uw->surface + sy * (uint32_t)uw->surface_w;
            uint32_t *drow = dst + (uint32_t)(cy + y) * ppx + (uint32_t)cx;
            for (int x = 0; x < cw; x++)
                drow[x] = srow[(uint32_t)((x * uw->surface_w) / cw)];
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
                                WIN_FLAG_CLOSABLE | WIN_FLAG_NOFILTER);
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
    gui_needs_redraw = 1;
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

void gui_win_cleanup_pid(uint32_t pid)
{
    if (pid == 0) return;
    for (int i = 0; i < GUI_MAX_WINDOWS; i++) {
        if (gui_user_win[i].owner_pid == pid && gui_windows[i].id != -1)
            gui_destroy_window_immediate(i);
    }
}
