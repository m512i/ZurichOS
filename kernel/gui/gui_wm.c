/* ZurichOS GUI - Window Manager
 * Window creation, destruction, focus, z-order, content helpers
 */

#include <gui/gui_internal.h>


gui_window_t gui_windows[GUI_MAX_WINDOWS];
int gui_window_order[GUI_MAX_WINDOWS];
int gui_window_count = 0;
int gui_focused_id = -1;
int gui_screen_w, gui_screen_h;
int gui_running = 0;
int gui_needs_redraw = 1;
int gui_hover_close_win = -1;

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

    strncpy(win->title, title, GUI_MAX_TITLE - 1);
    win->title[GUI_MAX_TITLE - 1] = '\0';

    gui_window_order[gui_window_count] = slot;
    gui_window_count++;

    gui_focus_window(slot);
    gui_needs_redraw = 1;
    return slot;
}

void gui_destroy_window(int id)
{
    if (id < 0 || id >= GUI_MAX_WINDOWS || gui_windows[id].id == -1) return;

    
    if (gui_windows[id].on_destroy) {
        gui_windows[id].on_destroy(id);
    }

    
    if (gui_windows[id].userdata) {
        kfree(gui_windows[id].userdata);
        gui_windows[id].userdata = NULL;
    }

    gui_windows[id].id = -1;
    gui_windows[id].flags = 0;
    gui_windows[id].on_paint = NULL;
    gui_windows[id].on_key = NULL;
    gui_windows[id].on_mouse = NULL;
    gui_windows[id].on_destroy = NULL;

    int found = 0;
    for (int i = 0; i < gui_window_count; i++) {
        if (gui_window_order[i] == id) found = 1;
        if (found && i + 1 < gui_window_count) {
            gui_window_order[i] = gui_window_order[i + 1];
        }
    }
    if (found) gui_window_count--;

    if (gui_focused_id == id) {
        gui_focused_id = (gui_window_count > 0) ? gui_window_order[gui_window_count - 1] : -1;
    }
    gui_needs_redraw = 1;
}

void gui_destroy_all_windows(void)
{
    for (int i = 0; i < GUI_MAX_WINDOWS; i++) {
        if (gui_windows[i].id != -1) {
            gui_destroy_window(i);
        }
    }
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
    (void)win_id;
    gui_needs_redraw = 1;
}
