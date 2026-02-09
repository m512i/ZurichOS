/* ZurichOS GUI - Drawing & Hit Testing
 * Desktop, taskbar, windows, cursor, menus, hit tests
 */

#include <gui/gui_internal.h>
#include <gui/gui_cursor.h>

void gui_draw_desktop(void)
{
    if (gui_wallpaper_loaded()) {
        gui_wallpaper_draw();
    } else {
        fb_fill_rect(0, 0, gui_screen_w, gui_screen_h - GUI_TASKBAR_HEIGHT, GUI_COLOR_DESKTOP);
    }

    
    uint32_t wm_bg = gui_wallpaper_loaded() ? FB_RGB(0, 0, 0) : GUI_COLOR_DESKTOP;
    uint32_t wm_fg = gui_wallpaper_loaded() ? FB_RGB(120, 120, 120) : FB_RGB(60, 60, 60);
    fb_draw_string(gui_screen_w - 160, gui_screen_h - GUI_TASKBAR_HEIGHT - 20,
                   "ZurichOS 0.2.0", wm_fg, wm_bg);
}

void gui_draw_taskbar(void)
{
    int ty = gui_screen_h - GUI_TASKBAR_HEIGHT;
    int text_y = ty + (GUI_TASKBAR_HEIGHT - 16) / 2;

    
    fb_fill_rect(0, ty, gui_screen_w, GUI_TASKBAR_HEIGHT, GUI_COLOR_TASKBAR);
    fb_draw_hline(0, ty, gui_screen_w, FB_RGB(50, 50, 50));

    
    
    int start_w = 40;
    int btn_w = 44;  
    int btn_gap = 2;
    int n_btns = 0;
    for (int i = 0; i < gui_window_count; i++)
        if (gui_windows[gui_window_order[i]].id != -1) n_btns++;
    int center_w = start_w + (n_btns > 0 ? 8 + n_btns * (btn_w + btn_gap) : 0);
    int cx = (gui_screen_w - center_w) / 2;

    
    int sb_x = cx;
    int sb_y = ty + 6;
    int sb_h = GUI_TASKBAR_HEIGHT - 12;
    uint32_t sbg = (gui_menu_active == MENU_START) ? FB_RGB(55, 55, 55) : FB_RGB(42, 42, 42);
    fb_fill_rect(sb_x, sb_y, start_w, sb_h, sbg);
    
    fb_draw_string(sb_x + (start_w - 8) / 2, text_y, "Z", FB_RGB(96, 200, 255), sbg);

    
    int abx = cx + start_w + 8;
    for (int i = 0; i < gui_window_count; i++) {
        int wid = gui_window_order[i];
        gui_window_t *w = &gui_windows[wid];
        if (w->id == -1) continue;

        int is_focused = (wid == gui_focused_id);
        int is_minimized = (w->flags & WIN_FLAG_MINIMIZED) != 0;
        uint32_t abg = is_focused ? FB_RGB(55, 55, 55) :
                       is_minimized ? FB_RGB(36, 36, 36) : FB_RGB(42, 42, 42);
        fb_fill_rect(abx, sb_y, btn_w, sb_h, abg);

        
        if (is_focused) {
            int ind_w = 16;
            fb_fill_rect(abx + (btn_w - ind_w) / 2, ty + GUI_TASKBAR_HEIGHT - 3, ind_w, 2, FB_RGB(96, 200, 255));
        } else if (!is_minimized) {
            
            fb_fill_rect(abx + (btn_w - 4) / 2, ty + GUI_TASKBAR_HEIGHT - 3, 4, 2, FB_RGB(120, 120, 120));
        }

        
        char ic = w->title[0];
        uint32_t ifg = is_focused ? FB_RGB(255, 255, 255) : FB_RGB(160, 160, 160);
        fb_draw_char(abx + (btn_w - 8) / 2, text_y, ic, ifg, abg);
        abx += btn_w + btn_gap;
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
    fb_draw_string(gui_screen_w - 52, text_y, clock, FB_RGB(200, 200, 200), GUI_COLOR_TASKBAR);
}


static int draw_ease_out(int t) {
    int inv = 256 - t;
    int c = (inv * inv) >> 8;
    c = (c * inv) >> 8;
    return 256 - c;
}
static int draw_ease_in(int t) {
    int c = (t * t) >> 8;
    c = (c * t) >> 8;
    return c;
}
static int draw_lerp(int a, int b, int t256) {
    return a + ((b - a) * t256) / 256;
}

void gui_draw_window(gui_window_t *w)
{
    if (!(w->flags & WIN_FLAG_VISIBLE)) return;

    int anim = w->anim_type;

    
    if ((w->flags & WIN_FLAG_MINIMIZED) && anim != ANIM_MINIMIZE && anim != ANIM_RESTORE)
        return;

    
    int raw_t = 0;
    if (anim != ANIM_NONE && ANIM_DURATION > 0) {
        raw_t = (w->anim_tick * 256) / ANIM_DURATION;
        if (raw_t > 256) raw_t = 256;
    }

    
    int ax, ay, aw, ah;
    if (anim != ANIM_NONE) {
        int t;
        switch (anim) {
        case ANIM_OPEN: case ANIM_RESTORE: case ANIM_MAXIMIZE:
            t = draw_ease_out(raw_t); break;
        case ANIM_CLOSE: case ANIM_MINIMIZE:
            t = draw_ease_in(raw_t); break;
        case ANIM_UNMAXIMIZE:
            t = draw_ease_out(raw_t); break;
        default: t = raw_t; break;
        }
        ax = draw_lerp(w->ax0, w->ax1, t);
        ay = draw_lerp(w->ay0, w->ay1, t);
        aw = draw_lerp(w->aw0, w->aw1, t);
        ah = draw_lerp(w->ah0, w->ah1, t);
        if (aw < 20) aw = 20;
        if (ah < 20) ah = 20;
    } else {
        ax = w->x; ay = w->y; aw = w->w; ah = w->h;
    }

    int active = (w->flags & WIN_FLAG_FOCUSED) != 0;
    int skip_content = (anim == ANIM_CLOSE || anim == ANIM_MINIMIZE);

    
    fb_fill_rect(ax + 8, ay + 8, aw, ah, FB_RGB(2, 2, 2));
    fb_fill_rect(ax + 5, ay + 5, aw, ah, FB_RGB(6, 6, 6));
    fb_fill_rect(ax + 2, ay + 2, aw, ah, FB_RGB(12, 12, 12));

    
    uint32_t win_bg = GUI_COLOR_WINDOW_BG;
    fb_fill_rect(ax, ay, aw, ah, win_bg);

    
    uint32_t bdr = active ? FB_RGB(68, 68, 68) : FB_RGB(48, 48, 48);
    fb_draw_rect(ax, ay, aw, ah, bdr);

    
    if (active)
        fb_draw_hline(ax + 1, ay, aw - 2, FB_RGB(96, 200, 255));

    
    int title_y = ay + (GUI_TITLEBAR_HEIGHT - 16) / 2;
    uint32_t title_fg = active ? FB_RGB(255, 255, 255) : FB_RGB(130, 130, 130);
    if (aw > 160)
        fb_draw_string(ax + 14, title_y, w->title, title_fg, win_bg);

    
    int btn_zone_w = 46;
    int btn_zone_h = GUI_TITLEBAR_HEIGHT;
    uint32_t glyph_fg = active ? FB_RGB(200, 200, 200) : FB_RGB(110, 110, 110);

    if (aw > 3 * btn_zone_w + 20) {
        
        if (w->flags & WIN_FLAG_CLOSABLE) {
            int cbx = ax + aw - btn_zone_w;
            int hover = (gui_hover_close_win == w->id);
            if (hover) {
                fb_fill_rect(cbx, ay + 1, btn_zone_w - 1, btn_zone_h - 2, FB_RGB(196, 43, 28));
                fb_draw_string(cbx + 19, title_y, "x", FB_COLOR_WHITE, FB_RGB(196, 43, 28));
            } else {
                fb_draw_string(cbx + 19, title_y, "x", glyph_fg, win_bg);
            }
        }

        
        int max_x = ax + aw - 2 * btn_zone_w;
        int gly_y = ay + (GUI_TITLEBAR_HEIGHT - 10) / 2;
        if (w->flags & WIN_FLAG_MAXIMIZED) {
            fb_draw_rect(max_x + 20, gly_y, 8, 7, glyph_fg);
            fb_draw_rect(max_x + 18, gly_y + 2, 8, 7, glyph_fg);
        } else {
            fb_draw_rect(max_x + 19, gly_y, 9, 9, glyph_fg);
        }

        
        int min_x = ax + aw - 3 * btn_zone_w;
        fb_draw_hline(min_x + 18, ay + GUI_TITLEBAR_HEIGHT / 2, 10, glyph_fg);
    }

    
    if (!skip_content) {
        int cx = ax + GUI_BORDER_WIDTH;
        int cy = ay + GUI_TITLEBAR_HEIGHT;
        int cw = aw - 2 * GUI_BORDER_WIDTH;
        int ch = ah - GUI_TITLEBAR_HEIGHT - GUI_BORDER_WIDTH;
        if (w->on_paint && cw > 0 && ch > 0)
            w->on_paint(w->id, cx, cy, cw, ch);
    }

    
    if ((w->flags & WIN_FLAG_RESIZABLE) && !(w->flags & WIN_FLAG_MAXIMIZED) && !skip_content) {
        uint32_t gc = FB_RGB(70, 70, 70);
        int rx = ax + aw - 4, ry = ay + ah - 4;
        fb_fill_rect(rx, ry, 2, 2, gc);
        fb_fill_rect(rx - 4, ry, 2, 2, gc);
        fb_fill_rect(rx, ry - 4, 2, 2, gc);
    }

}

void gui_draw_menu(menu_item_t *items, int count, int mx, int my)
{
    int mw = 200;
    int item_h = 28;
    int pad = 6;
    int mh = count * item_h + pad * 2;

    if (mx + mw > gui_screen_w) mx = gui_screen_w - mw;
    if (my + mh > gui_screen_h - GUI_TASKBAR_HEIGHT) my = my - mh;
    gui_menu_x = mx;
    gui_menu_y = my;

    
    fb_fill_rect(mx + 6, my + 6, mw, mh, FB_RGB(2, 2, 2));
    fb_fill_rect(mx + 3, my + 3, mw, mh, FB_RGB(8, 8, 8));
    
    fb_fill_rect(mx, my, mw, mh, FB_RGB(44, 44, 44));
    fb_draw_rect(mx, my, mw, mh, FB_RGB(60, 60, 60));

    for (int i = 0; i < count; i++) {
        int iy = my + pad + i * item_h;
        int ty = iy + (item_h - 16) / 2;
        if (i == gui_menu_hover) {
            fb_fill_rect(mx + 4, iy + 1, mw - 8, item_h - 2, FB_RGB(60, 60, 60));
            fb_draw_string(mx + 20, ty, items[i].label, FB_COLOR_WHITE, FB_RGB(60, 60, 60));
        } else {
            fb_draw_string(mx + 20, ty, items[i].label, FB_RGB(200, 200, 200), FB_RGB(44, 44, 44));
        }
    }
}

void gui_draw_cursor(int cx, int cy)
{
    framebuffer_t *fb = fb_get_info();
    if (!fb || !fb->back_buffer) return;
    gui_cursor_draw(fb->back_buffer, fb->pitch, cx, cy, gui_screen_w, gui_screen_h);
}


void gui_about_paint(int win_id, int cx, int cy, int cw, int ch)
{
    (void)win_id;
    
    struct { int y; const char *text; uint32_t color; } lines[] = {
        { 16,  "ZurichOS",                FB_RGB(255, 255, 255) },
        { 36,  "Version 0.2.0",           FB_RGB(180, 180, 180) },
        { 60,  "A hobby operating system", FB_RGB(160, 160, 160) },
        { 80,  "written from scratch.",    FB_RGB(160, 160, 160) },
        { 110, "Kernel: i686 SMP",         FB_RGB(130, 130, 130) },
        { 130, "GUI: ZurichDE 0.1",        FB_RGB(130, 130, 130) },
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
    int btn_zone_w = 46;
    int cbx = w->x + w->w - btn_zone_w;
    return gui_point_in_rect(x, y, cbx, w->y, btn_zone_w, GUI_TITLEBAR_HEIGHT);
}

int gui_in_minimize_btn(gui_window_t *w, int x, int y)
{
    int btn_zone_w = 46;
    int mbx = w->x + w->w - 3 * btn_zone_w;
    return gui_point_in_rect(x, y, mbx, w->y, btn_zone_w, GUI_TITLEBAR_HEIGHT);
}

int gui_in_maximize_btn(gui_window_t *w, int x, int y)
{
    int btn_zone_w = 46;
    int mbx = w->x + w->w - 2 * btn_zone_w;
    return gui_point_in_rect(x, y, mbx, w->y, btn_zone_w, GUI_TITLEBAR_HEIGHT);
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
