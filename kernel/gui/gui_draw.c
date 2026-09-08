/* ZurichOS GUI - Drawing & Hit Testing
 * Desktop, taskbar, windows, cursor, menus, hit tests
 *
 * Chrome uses plain rectangle fills and the built-in bitmap font
 * (fb_draw_string) - no AA, no per-pixel blending.
 */

#include <gui/gui_internal.h>
#include <gui/gui_cursor.h>
#include <drivers/pit.h>
#include <string.h>


void gui_fill_round(int x, int y, int w, int h, int r, uint32_t color)
{
    (void)r;
    if (w <= 0 || h <= 0) return;
    fb_fill_rect(x, y, w, h, color);
}

void gui_fill_round_a(int x, int y, int w, int h, int r, uint32_t rgb, unsigned int a)
{
    (void)r;
    (void)a;
    if (w <= 0 || h <= 0) return;
    fb_fill_rect(x, y, w, h, rgb);
}

void gui_draw_round_outline(int x, int y, int w, int h, int r, uint32_t color)
{
    (void)r;
    fb_draw_rect(x, y, w, h, color);
}

void gui_soft_shadow(int x, int y, int w, int h, int r)
{
    (void)r;
    fb_fill_rect(x + 3, y + 3, w, h, 0x000000);
}

void gui_draw_text_center(int x, int y, int w, int h, const char *s, int px,
                          uint32_t fg, uint32_t bg)
{
    (void)px;
    int tw = (int)strlen(s) * FB_FONT_WIDTH;
    int tx = x + (w - tw) / 2;
    if (tx < x) tx = x;
    int ty = y + (h - FB_FONT_HEIGHT) / 2;
    if (ty < y) ty = y;
    fb_draw_string(tx, ty, s, fg, bg);
}

void gui_draw_desktop(void)
{
    if (gui_wallpaper_loaded()) {
        gui_wallpaper_draw();
    } else {
        fb_fill_rect(0, 0, gui_screen_w, gui_screen_h - GUI_TASKBAR_HEIGHT, GUI_COLOR_DESKTOP);
    }

    uint32_t wm_fg = gui_wallpaper_loaded() ? FB_RGB(120, 120, 120) : GUI_TEXT_FAINT;
    int w = (int)strlen("ZurichOS 0.2.0") * FB_FONT_WIDTH;
    uint32_t wm_bg = gui_wallpaper_loaded() ? GUI_BAR : GUI_COLOR_DESKTOP;
    fb_draw_string(gui_screen_w - 4 - w, gui_screen_h - GUI_TASKBAR_HEIGHT - 20,
                   "ZurichOS 0.2.0", wm_fg, wm_bg);
}

static void fmt_uptime(char *buf, int n)
{
    uint64_t s = pit_get_uptime_ms() / 1000;
    unsigned int sec = (unsigned int)(s % 60);
    unsigned int min = (unsigned int)((s / 60) % 60);
    unsigned int hr  = (unsigned int)(s / 3600);
    char *q = buf;
    if (hr > 0) {
        if (hr >= 10) *q++ = (char)('0' + hr / 10);
        *q++ = (char)('0' + hr % 10);
        *q++ = ':';
    } else {
        *q++ = 'U';
        *q++ = 'P';
        *q++ = ' ';
    }
    *q++ = (char)('0' + min / 10);
    *q++ = (char)('0' + min % 10);
    *q++ = ':';
    *q++ = (char)('0' + sec / 10);
    *q++ = (char)('0' + sec % 10);
    *q++ = '\0';
    (void)n;
}

void gui_draw_taskbar(void)
{
    int ty = gui_screen_h - GUI_TASKBAR_HEIGHT;
    int r = GUI_PILL_RADIUS;

    fb_fill_rect(0, ty, gui_screen_w, GUI_TASKBAR_HEIGHT, GUI_BAR);
    fb_draw_hline(0, ty, gui_screen_w, GUI_EDGE);

    int start_w = 40;
    int btn_w = 44;
    int btn_gap = 2;
    int n_btns = 0;
    for (int i = 0; i < gui_window_count; i++)
        if (gui_windows[gui_window_order[i]].id != -1) n_btns++;
    int center_w = start_w + (n_btns > 0 ? 8 + n_btns * (btn_w + btn_gap) : 0);
    int cx = (gui_screen_w - center_w) / 2;

    int sb_y = ty + 6;
    int sb_h = GUI_TASKBAR_HEIGHT - 12;

    /* start pill */
    int start_open = (gui_menu_active == MENU_START);
    gui_fill_round(cx, sb_y, start_w, sb_h, r,
                   start_open ? GUI_ACCENT_PILL : GUI_SURFACE_LIFT);
    gui_draw_text_center(cx, sb_y, start_w, sb_h, "Z", 15,
                         start_open ? FB_COLOR_WHITE : GUI_ACCENT_HI,
                         start_open ? GUI_ACCENT_PILL : GUI_SURFACE_LIFT);

    /* app buttons */
    int abx = cx + start_w + 8;
    for (int i = 0; i < gui_window_count; i++) {
        int wid = gui_window_order[i];
        gui_window_t *w = &gui_windows[wid];
        if (w->id == -1) continue;

        int is_focused = (wid == gui_focused_id);
        int is_minimized = (w->flags & WIN_FLAG_MINIMIZED) != 0;
        gui_fill_round(abx, sb_y, btn_w, sb_h, r,
                       is_focused ? GUI_SURFACE_LIFT : GUI_SURFACE_ALT);

        if (is_focused) {
            gui_fill_round(abx + (btn_w - 16) / 2, ty + sb_h - 5, 16, 3, 2, GUI_ACCENT_HI);
        } else if (!is_minimized) {
            gui_fill_round(abx + (btn_w - 4) / 2, ty + sb_h - 4, 4, 2, 2, GUI_TEXT_FAINT);
        }

        char ic[2];
        ic[0] = w->title[0];
        ic[1] = '\0';
        uint32_t ifg = is_focused ? GUI_TEXT : (is_minimized ? GUI_TEXT_FAINT : GUI_TEXT_DIM);
        gui_draw_text_center(abx, sb_y, btn_w, sb_h, ic, 13, ifg,
                             is_focused ? GUI_SURFACE_LIFT : GUI_SURFACE_ALT);
        abx += btn_w + btn_gap;
    }

    char up[16];
    rtc_time_t now;
    char ft[9];
    rtc_get_time(&now);
    rtc_format_time(&now, ft);
    char clock[6];
    clock[0] = ft[0];
    clock[1] = ft[1];
    clock[2] = ':';
    clock[3] = ft[3];
    clock[4] = ft[4];
    clock[5] = '\0';
    memset(up, 0, sizeof(up));
    fmt_uptime(up, sizeof(up));

    int px_up = 13, px_ck = 13;
    int uw = (int)strlen(up) * FB_FONT_WIDTH;
    int cw = (int)strlen(clock) * FB_FONT_WIDTH;
    int cpl = 10;
    int clin_w = cw + cpl * 2;
    int uplin_w = uw + cpl * 2;
    int cx2 = gui_screen_w - 12 - clin_w;
    int ux = cx2 - 6 - uplin_w;

    gui_fill_round(ux, sb_y, uplin_w, sb_h, r, GUI_SURFACE_ALT);
    gui_draw_text_center(ux, sb_y, uplin_w, sb_h, up, px_up, GUI_TEXT_DIM, GUI_SURFACE_ALT);
    gui_fill_round(cx2, sb_y, clin_w, sb_h, r, GUI_SURFACE_LIFT);
    gui_draw_text_center(cx2, sb_y, clin_w, sb_h, clock, px_ck, GUI_TEXT, GUI_SURFACE_LIFT);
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

    gui_soft_shadow(ax, ay, aw, ah, GUI_PILL_RADIUS);

    uint32_t win_bg = GUI_COLOR_WINDOW_BG;
    fb_fill_rect(ax, ay, aw, ah, win_bg);

    uint32_t bdr = active ? GUI_SURFACE_LIFT : GUI_EDGE;
    fb_draw_rect(ax, ay, aw, ah, bdr);

    if (active)
        fb_draw_hline(ax + 1, ay, aw - 2, GUI_ACCENT);

    {
        uint32_t title_fg = active ? GUI_TEXT : GUI_TEXT_DIM;
        int maxw = aw - 3 * 46 - 10;
        int maxlen = (maxw > 0) ? (maxw / FB_FONT_WIDTH) : 0;
        if (aw > 160) {
            char tb[64];
            int n = 0;
            for (; n < 63 && w->title[n] && n < maxlen; n++) tb[n] = w->title[n];
            tb[n] = '\0';
            fb_draw_string(ax + 13, ay + (GUI_TITLEBAR_HEIGHT - FB_FONT_HEIGHT) / 2,
                           tb, title_fg, win_bg);
        }
    }

    int btn_zone_w = 46;
    int btn_zone_h = GUI_TITLEBAR_HEIGHT;

    if (aw > 3 * btn_zone_w + 20) {
        if (w->flags & WIN_FLAG_CLOSABLE) {
            int cbx = ax + aw - btn_zone_w;
            int hover = (gui_hover_close_win == w->id);
            if (hover) {
                gui_fill_round(cbx + 4, ay + 3, btn_zone_w - 8, btn_zone_h - 6,
                               GUI_PILL_RADIUS, GUI_DANGER);
                gui_draw_text_center(cbx, ay, btn_zone_w, btn_zone_h, "x", 13,
                                     FB_COLOR_WHITE, GUI_DANGER);
            } else {
                gui_draw_text_center(cbx, ay, btn_zone_w, btn_zone_h, "x", 13,
                                     GUI_TEXT_FAINT, win_bg);
            }
        }

        int max_x = ax + aw - 2 * btn_zone_w;
        int gly_y = ay + (GUI_TITLEBAR_HEIGHT - 10) / 2;
        if (w->flags & WIN_FLAG_MAXIMIZED) {
            fb_draw_rect(max_x + 20, gly_y, 8, 7, GUI_TEXT_FAINT);
            fb_draw_rect(max_x + 18, gly_y + 2, 8, 7, GUI_TEXT_FAINT);
        } else {
            fb_draw_rect(max_x + 19, gly_y, 9, 9, GUI_TEXT_FAINT);
        }

        int min_x = ax + aw - 3 * btn_zone_w;
        fb_draw_hline(min_x + 18, ay + GUI_TITLEBAR_HEIGHT / 2, 10, GUI_TEXT_FAINT);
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
        uint32_t gc = GUI_EDGE;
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

    gui_soft_shadow(mx, my, mw, mh, GUI_PANEL_RADIUS);
    gui_fill_round(mx, my, mw, mh, GUI_PANEL_RADIUS, GUI_SURFACE);
    gui_draw_round_outline(mx, my, mw, mh, GUI_PANEL_RADIUS, GUI_EDGE);

    for (int i = 0; i < count; i++) {
        int iy = my + pad + i * item_h;
        int ay = iy + (item_h - FB_FONT_HEIGHT) / 2;
        int er = GUI_PILL_RADIUS;
        if (i == gui_menu_hover) {
            gui_fill_round(mx + 4, iy + 1, mw - 8, item_h - 2, er, GUI_SURFACE_LIFT);
            gui_fill_round(mx + 4, iy + 5, 3, item_h - 10, 1, GUI_ACCENT);
            fb_draw_string(mx + 22, ay, items[i].label, GUI_TEXT, GUI_SURFACE_LIFT);
        } else {
            fb_draw_string(mx + 22, ay, items[i].label, GUI_TEXT_DIM, GUI_SURFACE);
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
    uint32_t bg = GUI_COLOR_WINDOW_BG;
    struct { int y; const char *text; uint32_t color; } lines[] = {
        { 16,  "ZurichOS",          GUI_ACCENT_HI },
        { 38,  "Version 0.2.0",     GUI_TEXT },
        { 58,  "A hobby operating", GUI_TEXT_DIM },
        { 76,  "system written",    GUI_TEXT_DIM },
        { 94,  "from scratch.",     GUI_TEXT_DIM },
        { 120, "Kernel: i686 SMP",  GUI_TEXT_FAINT },
        { 138, "GUI: ZurichDE 0.2", GUI_TEXT_FAINT },
    };
    for (int i = 0; i < 7; i++) {
        if (lines[i].y + FB_FONT_HEIGHT > ch) break;
        int wd = (int)strlen(lines[i].text) * FB_FONT_WIDTH;
        int tx = cx + 20 + (i == 0 ? (cw - 40 > wd ? (cw - 40 - wd) / 2 : 0) : 0);
        fb_draw_string(tx, cy + lines[i].y, lines[i].text, lines[i].color, bg);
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
