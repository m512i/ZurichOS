/* ZurichOS GUI - Window Manager
 * Window creation, destruction, focus, z-order, content helpers
 */

#include <gui/gui_internal.h>
#include <gui/gui_cursor.h>
#include <gui/gui_settings.h>
#include <drivers/pit.h>


gui_window_t gui_windows[GUI_MAX_WINDOWS];
int gui_window_order[GUI_MAX_WINDOWS];
int gui_window_count = 0;
int gui_focused_id = -1;
int gui_screen_w, gui_screen_h;
int gui_running = 0;
int gui_needs_redraw = 1;
int gui_cursor_dirty = 0;
int gui_hover_close_win = -1;
int gui_user_dirty_win = -1;
int gui_taskbar_dirty = 0;

void gui_init(void)
{
    framebuffer_t *fbi = fb_get_info();
    gui_screen_w = (int)fbi->width;
    gui_screen_h = (int)fbi->height;

    for (int i = 0; i < GUI_MAX_WINDOWS; i++) {
        memset(&gui_windows[i], 0, sizeof(gui_window_t));
        gui_windows[i].id = -1;
    }
    gui_window_count = 0;
    gui_focused_id = -1;
    gui_needs_redraw = 1;
    gui_user_dirty_win = -1;
    gui_taskbar_dirty = 0;
    gui_menu_active = MENU_NONE;
    gui_menu_hover = -1;
    gui_menu_target_win = -1;
    gui_menu_target_icon = -1;
    gui_desktop_reset_ui();

    gui_win_reset_all();

    gui_cursor_init();
    gui_settings_init();

    serial_puts("[GUI] Initialized\n");
}

static int alloc_window(void)
{
    for (int i = 0; i < GUI_MAX_WINDOWS; i++) {
        if (gui_windows[i].id == -1) return i;
    }
    return -1;
}

int gui_create_window(const char *title, int x, int y, int w, int h, uint32_t flags)
{
    int slot = alloc_window();
    if (slot < 0) return -1;

    gui_window_t *win = &gui_windows[slot];
    win->id = slot;
    win->x = x;
    win->y = y;
    win->w = w;
    win->h = h;
    win->flags = flags | WIN_FLAG_VISIBLE;
    win->on_paint = NULL;
    win->on_key = NULL;
    win->on_mouse = NULL;
    win->on_destroy = NULL;
    win->userdata = NULL;
    win->drag_ox = 0;
    win->drag_oy = 0;
    win->resize_edge = RESIZE_NONE;
    win->resize_ox = 0;
    win->resize_oy = 0;
    win->resize_ow = 0;
    win->resize_oh = 0;
    win->resize_osx = 0;
    win->resize_osy = 0;
    win->on_resize = NULL;
    win->saved_x = x;
    win->saved_y = y;
    win->saved_w = w;
    win->saved_h = h;

    win->anim_type = ANIM_NONE;
    win->anim_tick = 0;

    strncpy(win->title, title, GUI_MAX_TITLE - 1);
    win->title[GUI_MAX_TITLE - 1] = '\0';

    gui_window_order[gui_window_count] = slot;
    gui_window_count++;

    gui_focus_window(slot);

    /* Start open animation: scale up from 92% center */
    int cx = x + w / 2, cy = y + h / 2;
    int sw = w * 92 / 100, sh = h * 92 / 100;
    gui_anim_start(slot, ANIM_OPEN,
                   cx - sw/2, cy - sh/2 + 12, sw, sh,
                   x, y, w, h);

    gui_needs_redraw = 1;
    return slot;
}

void gui_destroy_window(int id)
{
    if (id < 0 || id >= GUI_MAX_WINDOWS || gui_windows[id].id == -1) return;

    /* If already animating close, skip */
    if (gui_windows[id].anim_type == ANIM_CLOSE) return;

    /* Start close animation: shrink to 92% center + fade */
    gui_window_t *w = &gui_windows[id];
    int cx = w->x + w->w / 2, cy = w->y + w->h / 2;
    int sw = w->w * 92 / 100, sh = w->h * 92 / 100;
    gui_anim_start(id, ANIM_CLOSE,
                   w->x, w->y, w->w, w->h,
                   cx - sw/2, cy - sh/2 + 12, sw, sh);
    gui_needs_redraw = 1;
}

void gui_destroy_window_immediate(int id)
{
    if (id < 0 || id >= GUI_MAX_WINDOWS || gui_windows[id].id == -1) return;

    gui_window_t *w = &gui_windows[id];
    if (w->on_destroy) w->on_destroy(w->id);
    if (w->userdata) { kfree(w->userdata); w->userdata = NULL; }
    int wid = w->id;
    w->id = -1; w->flags = 0;
    w->anim_type = ANIM_NONE;
    w->on_paint = NULL; w->on_key = NULL; w->on_mouse = NULL; w->on_destroy = NULL;
    int found = 0;
    for (int j = 0; j < gui_window_count; j++) {
        if (gui_window_order[j] == wid) found = 1;
        if (found && j + 1 < gui_window_count)
            gui_window_order[j] = gui_window_order[j + 1];
    }
    if (found) gui_window_count--;
    if (gui_focused_id == wid)
        gui_focused_id = (gui_window_count > 0)
            ? gui_window_order[gui_window_count - 1] : -1;
    gui_needs_redraw = 1;
}

void gui_destroy_all_windows(void)
{
    /* Immediate destroy — no animation (used during shutdown) */
    for (int i = 0; i < GUI_MAX_WINDOWS; i++) {
        gui_window_t *w = &gui_windows[i];
        if (w->id == -1) continue;
        if (w->on_destroy) w->on_destroy(w->id);
        if (w->userdata) { kfree(w->userdata); w->userdata = NULL; }
        w->id = -1;
        w->flags = 0;
        w->on_paint = NULL;
        w->on_key = NULL;
        w->on_mouse = NULL;
        w->on_destroy = NULL;
    }
    gui_window_count = 0;
    gui_focused_id = -1;
    gui_win_reset_all();
}

gui_window_t *gui_get_window(int id)
{
    if (id < 0 || id >= GUI_MAX_WINDOWS || gui_windows[id].id == -1) return NULL;
    return &gui_windows[id];
}

void gui_set_paint_callback(int id, gui_paint_fn fn)
{
    gui_window_t *w = gui_get_window(id);
    if (w) w->on_paint = fn;
}

void gui_set_key_callback(int id, gui_key_fn fn)
{
    gui_window_t *w = gui_get_window(id);
    if (w) w->on_key = fn;
}

void gui_set_mouse_callback(int id, gui_mouse_fn fn)
{
    gui_window_t *w = gui_get_window(id);
    if (w) w->on_mouse = fn;
}

void gui_focus_window(int id)
{
    if (id < 0 || id >= GUI_MAX_WINDOWS || gui_windows[id].id == -1) return;

    for (int i = 0; i < GUI_MAX_WINDOWS; i++) {
        gui_windows[i].flags &= ~WIN_FLAG_FOCUSED;
    }

    gui_windows[id].flags |= WIN_FLAG_FOCUSED;
    gui_focused_id = id;

    int pos = -1;
    for (int i = 0; i < gui_window_count; i++) {
        if (gui_window_order[i] == id) { pos = i; break; }
    }
    if (pos >= 0 && pos < gui_window_count - 1) {
        for (int i = pos; i < gui_window_count - 1; i++) {
            gui_window_order[i] = gui_window_order[i + 1];
        }
        gui_window_order[gui_window_count - 1] = id;
    }
    gui_needs_redraw = 1;
}

void gui_set_title(int id, const char *title)
{
    gui_window_t *w = gui_get_window(id);
    if (w) {
        strncpy(w->title, title, GUI_MAX_TITLE - 1);
        w->title[GUI_MAX_TITLE - 1] = '\0';
        gui_needs_redraw = 1;
    }
}

int gui_win_content_x(int win_id)
{
    gui_window_t *w = gui_get_window(win_id);
    return w ? w->x + GUI_BORDER_WIDTH : 0;
}

int gui_win_content_y(int win_id)
{
    gui_window_t *w = gui_get_window(win_id);
    return w ? w->y + GUI_TITLEBAR_HEIGHT : 0;
}

int gui_win_content_w(int win_id)
{
    gui_window_t *w = gui_get_window(win_id);
    return w ? w->w - 2 * GUI_BORDER_WIDTH : 0;
}

int gui_win_content_h(int win_id)
{
    gui_window_t *w = gui_get_window(win_id);
    return w ? w->h - GUI_TITLEBAR_HEIGHT - GUI_BORDER_WIDTH : 0;
}

void gui_win_fill_rect(int win_id, int x, int y, int w, int h, uint32_t color)
{
    int cx = gui_win_content_x(win_id);
    int cy = gui_win_content_y(win_id);
    int cw = gui_win_content_w(win_id);
    int ch = gui_win_content_h(win_id);

    int ax = cx + x, ay = cy + y;
    if (ax < cx) { w -= (cx - ax); ax = cx; }
    if (ay < cy) { h -= (cy - ay); ay = cy; }
    if (ax + w > cx + cw) w = cx + cw - ax;
    if (ay + h > cy + ch) h = cy + ch - ay;
    if (w > 0 && h > 0) fb_fill_rect(ax, ay, w, h, color);
}

void gui_win_draw_char(int win_id, int x, int y, char c, uint32_t fg, uint32_t bg)
{
    int cx = gui_win_content_x(win_id);
    int cy = gui_win_content_y(win_id);
    fb_draw_char(cx + x, cy + y, c, fg, bg);
}

void gui_win_draw_text(int win_id, int x, int y, const char *str, uint32_t fg, uint32_t bg)
{
    int cx = gui_win_content_x(win_id);
    int cy = gui_win_content_y(win_id);
    fb_draw_string(cx + x, cy + y, str, fg, bg);
}

void gui_invalidate(int win_id)
{
    if (win_id >= 0 && win_id < GUI_MAX_WINDOWS &&
        gui_windows[win_id].id != -1) {
        gui_user_dirty_win = win_id;
    } else {
        gui_needs_redraw = 1;
    }
}

/* ── Animation helpers ──────────────────────────────────────────── */

void gui_anim_start(int win_id, int type,
                    int x0, int y0, int w0, int h0,
                    int x1, int y1, int w1, int h1)
{
    if (win_id < 0 || win_id >= GUI_MAX_WINDOWS) return;
    gui_window_t *w = &gui_windows[win_id];
    w->anim_type = type;
    w->anim_tick = 0;
    w->ax0 = x0; w->ay0 = y0; w->aw0 = w0; w->ah0 = h0;
    w->ax1 = x1; w->ay1 = y1; w->aw1 = w1; w->ah1 = h1;
}

/* ── Animation tick ────────────────────────────────────────────── */
/* Throttle: only advance animation frames every ANIM_TICK_INTERVAL PIT ticks.
 * At 100Hz PIT, interval=3 gives ~33fps animation — smooth enough without
 * burning CPU on full redraws every loop iteration. */
#define ANIM_TICK_INTERVAL 3

void gui_anim_tick(void)
{
    static uint64_t last_anim_pit = 0;
    uint64_t now = pit_get_ticks();
    if (now - last_anim_pit < ANIM_TICK_INTERVAL) return;
    last_anim_pit = now;

    int any = 0;
    for (int i = 0; i < GUI_MAX_WINDOWS; i++) {
        gui_window_t *w = &gui_windows[i];
        if (w->id == -1) continue;
        if (w->anim_type == ANIM_NONE) continue;

        w->anim_tick++;
        any = 1;

        int done = (w->anim_tick >= ANIM_DURATION);

        switch (w->anim_type) {
        case ANIM_OPEN:
            if (done) {
                w->x = w->ax1; w->y = w->ay1;
                w->w = w->aw1; w->h = w->ah1;
                w->anim_type = ANIM_NONE;
            }
            break;

        case ANIM_CLOSE:
            if (done) {
                /* Actually destroy the window */
                w->anim_type = ANIM_NONE;
                if (w->on_destroy) w->on_destroy(w->id);
                if (w->userdata) { kfree(w->userdata); w->userdata = NULL; }
                int wid = w->id;
                w->id = -1; w->flags = 0;
                w->on_paint = NULL; w->on_key = NULL;
                w->on_mouse = NULL; w->on_destroy = NULL;
                int found = 0;
                for (int j = 0; j < gui_window_count; j++) {
                    if (gui_window_order[j] == wid) found = 1;
                    if (found && j + 1 < gui_window_count)
                        gui_window_order[j] = gui_window_order[j + 1];
                }
                if (found) gui_window_count--;
                if (gui_focused_id == wid)
                    gui_focused_id = (gui_window_count > 0)
                        ? gui_window_order[gui_window_count - 1] : -1;
            }
            break;

        case ANIM_MINIMIZE:
            if (done) {
                w->flags |= WIN_FLAG_MINIMIZED;
                w->flags &= ~WIN_FLAG_FOCUSED;
                w->anim_type = ANIM_NONE;
                /* Restore real geometry */
                w->x = w->ax0; w->y = w->ay0;
                w->w = w->aw0; w->h = w->ah0;
                /* Focus next visible window */
                if (gui_focused_id == w->id) {
                    gui_focused_id = -1;
                    for (int j = gui_window_count - 1; j >= 0; j--) {
                        int jid = gui_window_order[j];
                        if (gui_windows[jid].id != -1 &&
                            !(gui_windows[jid].flags & WIN_FLAG_MINIMIZED)) {
                            gui_focus_window(jid); break;
                        }
                    }
                }
            }
            break;

        case ANIM_RESTORE:
            if (done) {
                w->flags &= ~WIN_FLAG_MINIMIZED;
                w->x = w->ax1; w->y = w->ay1;
                w->w = w->aw1; w->h = w->ah1;
                w->anim_type = ANIM_NONE;
            }
            break;

        case ANIM_MAXIMIZE:
            if (done) {
                w->x = w->ax1; w->y = w->ay1;
                w->w = w->aw1; w->h = w->ah1;
                w->flags |= WIN_FLAG_MAXIMIZED;
                w->anim_type = ANIM_NONE;
            }
            break;

        case ANIM_UNMAXIMIZE:
            if (done) {
                w->x = w->ax1; w->y = w->ay1;
                w->w = w->aw1; w->h = w->ah1;
                w->flags &= ~WIN_FLAG_MAXIMIZED;
                w->anim_type = ANIM_NONE;
            }
            break;
        }
    }
    if (any) gui_needs_redraw = 1;
}
