/* ZurichOS GUI - Drawing & Hit Testing
 * Desktop, taskbar, windows, cursor, menus, hit tests
 */

#include <gui/gui_internal.h>

void gui_draw_desktop(void)
{
    if (gui_wallpaper_loaded()) {
        gui_wallpaper_draw();
    } else {
        fb_fill_rect(0, 0, gui_screen_w, gui_screen_h - GUI_TASKBAR_HEIGHT, GUI_COLOR_DESKTOP);
    }

    
    uint32_t wm_bg = gui_wallpaper_loaded() ? FB_RGB(0, 0, 0) : GUI_COLOR_DESKTOP;
    uint32_t wm_fg = gui_wallpaper_loaded() ? FB_RGB(180, 180, 200) : FB_RGB(35, 35, 55);
    fb_draw_string(gui_screen_w - 160, gui_screen_h - GUI_TASKBAR_HEIGHT - 20,
                   "ZurichOS 0.2.0", wm_fg, wm_bg);
}

void gui_draw_taskbar(void)
{
    int ty = gui_screen_h - GUI_TASKBAR_HEIGHT;

    fb_fill_rect(0, ty, gui_screen_w, GUI_TASKBAR_HEIGHT, GUI_COLOR_TASKBAR);
    fb_draw_hline(0, ty, gui_screen_w, FB_RGB(50, 50, 80));

    
    uint32_t zbg = (gui_menu_active == MENU_START) ? GUI_COLOR_TITLEBAR_ACTIVE : GUI_COLOR_BTN_BG;
    fb_fill_rect(2, ty + 2, 44, GUI_TASKBAR_HEIGHT - 4, zbg);
    fb_draw_rect(2, ty + 2, 44, GUI_TASKBAR_HEIGHT - 4, FB_RGB(60, 60, 90));
    fb_draw_string(10, ty + 6, "Z", GUI_COLOR_CLOCK_TEXT, zbg);
    fb_draw_string(20, ty + 6, "OS", GUI_COLOR_TASKBAR_TEXT, zbg);

    
    fb_draw_vline(50, ty + 4, GUI_TASKBAR_HEIGHT - 8, FB_RGB(50, 50, 80));

    
    int bx = 56;
    for (int i = 0; i < gui_window_count; i++) {
        int wid = gui_window_order[i];
        gui_window_t *w = &gui_windows[wid];
        if (w->id == -1) continue;

        int is_focused = (wid == gui_focused_id);
        int is_minimized = (w->flags & WIN_FLAG_MINIMIZED) != 0;
        uint32_t btn_bg = is_focused ? GUI_COLOR_TITLEBAR_ACTIVE :
                          is_minimized ? FB_RGB(35, 35, 55) : GUI_COLOR_BTN_BG;
        int btn_w = 140;
        fb_fill_rect(bx, ty + 2, btn_w, GUI_TASKBAR_HEIGHT - 4, btn_bg);
        if (is_focused) {
            fb_draw_hline(bx, ty + GUI_TASKBAR_HEIGHT - 3, btn_w, GUI_COLOR_CLOCK_TEXT);
        }
        char tbuf[18];
        strncpy(tbuf, w->title, 16);
        tbuf[16] = '\0';
        fb_draw_string(bx + 6, ty + 6, tbuf, GUI_COLOR_TASKBAR_TEXT, btn_bg);
        bx += btn_w + 3;
    }

    
    rtc_time_t now;
    rtc_get_time(&now);
    char clock[6];
    clock[0] = '0' + now.hour / 10;
    clock[1] = '0' + now.hour % 10;
    clock[2] = ':';
    clock[3] = '0' + now.minute / 10;
    clock[4] = '0' + now.minute % 10;
    clock[5] = '\0';
    fb_draw_string(gui_screen_w - 52, ty + 6, clock, GUI_COLOR_CLOCK_TEXT, GUI_COLOR_TASKBAR);
}

void gui_draw_window(gui_window_t *w)
{
    if (!(w->flags & WIN_FLAG_VISIBLE)) return;
    if (w->flags & WIN_FLAG_MINIMIZED) return;

    int active = (w->flags & WIN_FLAG_FOCUSED) != 0;
    uint32_t tb_color = active ? GUI_COLOR_TITLEBAR_ACTIVE : GUI_COLOR_TITLEBAR;

    
    fb_fill_rect(w->x + 4, w->y + 4, w->w, w->h, FB_RGB(10, 10, 18));

    
    fb_draw_rect(w->x, w->y, w->w, w->h, GUI_COLOR_WINDOW_BORDER);

    
    fb_fill_rect(w->x + 1, w->y + 1, w->w - 2, GUI_TITLEBAR_HEIGHT - 1, tb_color);

    
    fb_draw_string(w->x + 10, w->y + 4, w->title, GUI_COLOR_TITLE_TEXT, tb_color);

    
    int min_x = w->x + w->w - 3 * (WIN_BTN_SIZE + WIN_BTN_PAD);
    int btn_y = w->y + 4;
    fb_fill_rect(min_x, btn_y, WIN_BTN_SIZE, WIN_BTN_SIZE, FB_RGB(50, 50, 80));
    fb_draw_hline(min_x + 3, btn_y + WIN_BTN_SIZE - 4, WIN_BTN_SIZE - 6, GUI_COLOR_TITLE_TEXT);

    
    int max_x = w->x + w->w - 2 * (WIN_BTN_SIZE + WIN_BTN_PAD);
    fb_fill_rect(max_x, btn_y, WIN_BTN_SIZE, WIN_BTN_SIZE, FB_RGB(50, 50, 80));
    if (w->flags & WIN_FLAG_MAXIMIZED) {
        fb_draw_rect(max_x + 4, btn_y + 2, WIN_BTN_SIZE - 8, WIN_BTN_SIZE - 6, GUI_COLOR_TITLE_TEXT);
        fb_draw_rect(max_x + 2, btn_y + 4, WIN_BTN_SIZE - 8, WIN_BTN_SIZE - 6, GUI_COLOR_TITLE_TEXT);
    } else {
        fb_draw_rect(max_x + 3, btn_y + 3, WIN_BTN_SIZE - 6, WIN_BTN_SIZE - 6, GUI_COLOR_TITLE_TEXT);
    }

    
    if (w->flags & WIN_FLAG_CLOSABLE) {
        int cbx = w->x + w->w - (WIN_BTN_SIZE + WIN_BTN_PAD);
        int cby = w->y + 4;
        uint32_t close_color = (gui_hover_close_win == w->id) ? GUI_COLOR_CLOSE_HOVER : GUI_COLOR_CLOSE_BTN;
        fb_fill_rect(cbx, cby, WIN_BTN_SIZE, WIN_BTN_SIZE, close_color);
        fb_draw_string(cbx + 4, cby, "x", FB_COLOR_WHITE, close_color);
    }

    
    int cx = w->x + GUI_BORDER_WIDTH;
    int cy = w->y + GUI_TITLEBAR_HEIGHT;
    int cw = w->w - 2 * GUI_BORDER_WIDTH;
    int ch = w->h - GUI_TITLEBAR_HEIGHT - GUI_BORDER_WIDTH;
    fb_fill_rect(cx, cy, cw, ch, GUI_COLOR_WINDOW_BG);

    if (w->on_paint) {
        w->on_paint(w->id, cx, cy, cw, ch);
    }

    
    if ((w->flags & WIN_FLAG_RESIZABLE) && !(w->flags & WIN_FLAG_MAXIMIZED)) {
        uint32_t gc = FB_RGB(90, 90, 120);
        int bx = w->x + w->w - 3;
        int by = w->y + w->h - 3;
        fb_fill_rect(bx,     by,     2, 2, gc);
        fb_fill_rect(bx - 4, by,     2, 2, gc);
        fb_fill_rect(bx,     by - 4, 2, 2, gc);
        fb_fill_rect(bx - 8, by,     2, 2, gc);
        fb_fill_rect(bx - 4, by - 4, 2, 2, gc);
        fb_fill_rect(bx,     by - 8, 2, 2, gc);
    }
}

void gui_draw_menu(menu_item_t *items, int count, int mx, int my)
{
    int mw = 140;
    int item_h = 20;
    int mh = count * item_h + 4;

    if (mx + mw > gui_screen_w) mx = gui_screen_w - mw;
    if (my + mh > gui_screen_h - GUI_TASKBAR_HEIGHT) my = my - mh;
    gui_menu_x = mx;
    gui_menu_y = my;

    fb_fill_rect(mx + 3, my + 3, mw, mh, FB_RGB(10, 10, 18));
    fb_fill_rect(mx, my, mw, mh, FB_RGB(40, 40, 60));
    fb_draw_rect(mx, my, mw, mh, FB_RGB(70, 70, 100));

    for (int i = 0; i < count; i++) {
        int iy = my + 2 + i * item_h;
        if (i == gui_menu_hover) {
            fb_fill_rect(mx + 2, iy, mw - 4, item_h, GUI_COLOR_TITLEBAR_ACTIVE);
            fb_draw_string(mx + 4, iy + 2, items[i].label, FB_COLOR_WHITE, GUI_COLOR_TITLEBAR_ACTIVE);
        } else {
            fb_draw_string(mx + 4, iy + 2, items[i].label, GUI_COLOR_TASKBAR_TEXT, FB_RGB(40, 40, 60));
        }
    }
}

void gui_draw_cursor(int cx, int cy)
{
    static const char *cur[] = {
        "Xo..........",
        "XXo.........",
        "XWXo........",
        "XWWXo.......",
        "XWWWXo......",
        "XWWWWXo.....",
        "XWWWWWXo....",
        "XWWWWWWXo...",
        "XWWWWWWWXo..",
        "XWWWWWXXXo..",
        "XWWXWWXo....",
        "XWXoXWXo....",
        "XXo.XWXo....",
        "Xo..oXWXo...",
        ".....XWXo...",
        "......XXo...",
    };
    uint32_t *buf = fb_get_info()->back_buffer;
    uint32_t pitch = fb_get_info()->pitch;
    for (int dy = 0; dy < 16; dy++) {
        for (int dx = 0; dx < 12; dx++) {
            int px = cx + dx, py = cy + dy;
            if (px < 0 || px >= gui_screen_w || py < 0 || py >= gui_screen_h) continue;
            char c = cur[dy][dx];
            if (c == 'W')
                fb_put_pixel(buf, pitch, px, py, FB_COLOR_WHITE);
            else if (c == 'X')
                fb_put_pixel(buf, pitch, px, py, FB_COLOR_BLACK);
            else if (c == 'o')
                fb_put_pixel(buf, pitch, px, py, FB_RGB(80, 80, 80));
        }
    }
}


void gui_about_paint(int win_id, int cx, int cy, int cw, int ch)
{
    (void)win_id;
    
    struct { int y; const char *text; uint32_t color; } lines[] = {
        { 16,  "ZurichOS",                FB_TERM_CYAN },
        { 36,  "Version 0.2.0",           FB_TERM_FG },
        { 60,  "A hobby operating system", FB_TERM_FG },
        { 80,  "written from scratch.",    FB_TERM_FG },
        { 110, "Kernel: i686 SMP",         FB_TERM_BLUE },
        { 130, "GUI: ZurichDE 0.1",        FB_TERM_BLUE },
    };
    for (int i = 0; i < 6; i++) {
        if (lines[i].y + 16 > ch) break;  
        
        int max_chars = (cw - 20) / 8;
        if (max_chars <= 0) continue;
        char buf[64];
        int len = 0;
        const char *s = lines[i].text;
        while (s[len] && len < max_chars && len < 63) { buf[len] = s[len]; len++; }
        buf[len] = '\0';
        fb_draw_string(cx + 20, cy + lines[i].y, buf, lines[i].color, GUI_COLOR_WINDOW_BG);
    }
}



int gui_point_in_rect(int px, int py, int rx, int ry, int rw, int rh)
{
    return px >= rx && px < rx + rw && py >= ry && py < ry + rh;
}

int gui_window_at(int x, int y)
{
    for (int i = gui_window_count - 1; i >= 0; i--) {
        int wid = gui_window_order[i];
        gui_window_t *w = &gui_windows[wid];
        if (w->id == -1 || !(w->flags & WIN_FLAG_VISIBLE)) continue;
        if (w->flags & WIN_FLAG_MINIMIZED) continue;
        if (gui_point_in_rect(x, y, w->x, w->y, w->w, w->h)) return wid;
    }
    return -1;
}

int gui_in_titlebar(gui_window_t *w, int x, int y)
{
    return gui_point_in_rect(x, y, w->x, w->y, w->w, GUI_TITLEBAR_HEIGHT);
}

int gui_in_close_btn(gui_window_t *w, int x, int y)
{
    if (!(w->flags & WIN_FLAG_CLOSABLE)) return 0;
    int cbx = w->x + w->w - (WIN_BTN_SIZE + WIN_BTN_PAD);
    int cby = w->y + 4;
    return gui_point_in_rect(x, y, cbx, cby, WIN_BTN_SIZE, WIN_BTN_SIZE);
}

int gui_in_minimize_btn(gui_window_t *w, int x, int y)
{
    int mbx = w->x + w->w - 3 * (WIN_BTN_SIZE + WIN_BTN_PAD);
    int mby = w->y + 4;
    return gui_point_in_rect(x, y, mbx, mby, WIN_BTN_SIZE, WIN_BTN_SIZE);
}

int gui_in_maximize_btn(gui_window_t *w, int x, int y)
{
    int mbx = w->x + w->w - 2 * (WIN_BTN_SIZE + WIN_BTN_PAD);
    int mby = w->y + 4;
    return gui_point_in_rect(x, y, mbx, mby, WIN_BTN_SIZE, WIN_BTN_SIZE);
}

int gui_resize_edge(gui_window_t *w, int x, int y)
{
    if (!(w->flags & WIN_FLAG_RESIZABLE)) return RESIZE_NONE;
    if (w->flags & WIN_FLAG_MAXIMIZED) return RESIZE_NONE;

    int b = GUI_RESIZE_BORDER;
    int in_left   = (x >= w->x - b && x < w->x + b);
    int in_right  = (x >= w->x + w->w - b && x < w->x + w->w + b);
    int in_top    = (y >= w->y - b && y < w->y + b);
    int in_bottom = (y >= w->y + w->h - b && y < w->y + w->h + b);

    
    if (x < w->x - b || x >= w->x + w->w + b) return RESIZE_NONE;
    if (y < w->y - b || y >= w->y + w->h + b) return RESIZE_NONE;

    if (in_top && in_left)     return RESIZE_TOP_LEFT;
    if (in_top && in_right)    return RESIZE_TOP_RIGHT;
    if (in_bottom && in_left)  return RESIZE_BOTTOM_LEFT;
    if (in_bottom && in_right) return RESIZE_BOTTOM_RIGHT;
    if (in_left)               return RESIZE_LEFT;
    if (in_right)              return RESIZE_RIGHT;
    if (in_top)                return RESIZE_TOP;
    if (in_bottom)             return RESIZE_BOTTOM;

    return RESIZE_NONE;
}
