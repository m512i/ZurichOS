/* ZurichOS GUI - Drawing & Hit Testing
 * Desktop, taskbar, windows, cursor, menus, hit tests
 *
 * Chrome uses plain rectangle fills and the built-in bitmap font
 * (fb_draw_string) - no AA, no per-pixel blending.
 */

#include <gui/gui_internal.h>
#include <gui/gui_cursor.h>
#include <gui/gui_settings.h>
#include <drivers/pit.h>
#include <string.h>

static int gui_isqrt(int v)
{
    int r = 0;
    while ((r + 1) * (r + 1) <= v) r++;
    return r;
}

static int gui_round_inset(int y, int h, int r)
{
    if (r <= 0) return 0;
    if (r * 2 > h) r = h / 2;
    if (r <= 0) return 0;

    int dy;
    if (y < r) dy = r - 1 - y;
    else if (y >= h - r) dy = y - (h - r);
    else return 0;

    int rr = r * r - dy * dy;
    if (rr < 0) rr = 0;
    return r - gui_isqrt(rr);
}

void gui_fill_round(int x, int y, int w, int h, int r, uint32_t color)
{
    if (w <= 0 || h <= 0) return;
    if (r <= 0 || r * 2 > w || r * 2 > h) {
        fb_fill_rect(x, y, w, h, color);
        return;
    }
    for (int row = 0; row < h; row++) {
        int inset = gui_round_inset(row, h, r);
        fb_draw_hline(x + inset, y + row, w - 2 * inset, color);
    }
}

void gui_fill_round_a(int x, int y, int w, int h, int r, uint32_t rgb,
                      unsigned int a)
{
    if (w <= 0 || h <= 0 || a == 0) return;
    if (a >= 255) {
        gui_fill_round(x, y, w, h, r, rgb);
        return;
    }

    framebuffer_t *fb = fb_get_info();
    if (!fb || !fb->back_buffer) return;

    uint32_t stride = fb->pitch >> 2;
    uint32_t sr = (rgb >> 16) & 0xFF;
    uint32_t sg = (rgb >> 8) & 0xFF;
    uint32_t sb = rgb & 0xFF;

    for (int row = 0; row < h; row++) {
        int py = y + row;
        if (py < 0 || py >= (int)fb->height) continue;
        int inset = gui_round_inset(row, h, r);
        int sx = x + inset;
        int sw = w - 2 * inset;
        if (sx < 0) { sw += sx; sx = 0; }
        if (sx + sw > (int)fb->width) sw = (int)fb->width - sx;
        if (sw <= 0) continue;

        uint32_t *dst = &fb->back_buffer[py * stride + sx];
        for (int i = 0; i < sw; i++) {
            uint32_t d = dst[i];
            uint32_t dr = (d >> 16) & 0xFF;
            uint32_t dg = (d >> 8) & 0xFF;
            uint32_t db = d & 0xFF;
            uint32_t nr = (dr * (255 - a) + sr * a) / 255;
            uint32_t ng = (dg * (255 - a) + sg * a) / 255;
            uint32_t nb = (db * (255 - a) + sb * a) / 255;
            dst[i] = 0xFF000000 | (nr << 16) | (ng << 8) | nb;
        }
    }
}

void gui_draw_round_outline(int x, int y, int w, int h, int r, uint32_t color)
{
    if (w <= 0 || h <= 0) return;
    if (r <= 0 || r * 2 > w || r * 2 > h) {
        fb_draw_rect(x, y, w, h, color);
        return;
    }
    for (int row = 0; row < h; row++) {
        int inset = gui_round_inset(row, h, r);
        if (row == 0 || row == h - 1) {
            fb_draw_hline(x + inset, y + row, w - 2 * inset, color);
        } else {
            fb_draw_hline(x + inset, y + row, 1, color);
            fb_draw_hline(x + w - 1 - inset, y + row, 1, color);
        }
    }
}

void gui_soft_shadow(int x, int y, int w, int h, int r)
{
    if (!gui_settings_get()->shadows) return;
    /* Outlines only: the window itself covers the middle, so filling the
     * whole shadow area was wasted work on every full redraw. */
    gui_draw_round_outline(x + 5, y + 7, w, h, r, FB_RGB(5, 6, 9));
    gui_draw_round_outline(x + 2, y + 3, w, h, r, FB_RGB(10, 11, 16));
}

void gui_draw_text_center(int x, int y, int w, int h, const char *s, int px,
                          uint32_t fg, uint32_t bg)
{
    (void)px;
    int tw = fb_text_width(s);
    int tx = x + (w - tw) / 2;
    if (tx < x) tx = x;
    int ty = y + (h - FB_FONT_HEIGHT) / 2;
    if (ty < y) ty = y;
    fb_draw_string(tx, ty, s, fg, bg);
}

static void gui_draw_aurora_background(void)
{
    int h = gui_screen_h - GUI_TASKBAR_HEIGHT;
    uint32_t acc = gui_accent_color();
    int ar = (acc >> 16) & 0xFF;
    int ag = (acc >> 8) & 0xFF;
    int ab = acc & 0xFF;

    for (int y = 0; y < h; y++) {
        int t = (y * 255) / (h > 1 ? h - 1 : 1);
        int r = 10 + (22 * t) / 255;
        int g = 13 + (16 * t) / 255;
        int b = 26 + (38 * t) / 255;

        int dx = (gui_screen_w / 4);
        int dy = (h / 5);
        int glow = 0;
        if (y < h / 2) glow = (h / 2 - y) * 18 / (h / 2);
        r += (ar * glow) / 255;
        g += (ag * glow) / 255;
        b += (ab * glow) / 255;
        (void)dx; (void)dy;

        if (r > 255) r = 255;
        if (g > 255) g = 255;
        if (b > 255) b = 255;
        fb_draw_hline(0, y, gui_screen_w, FB_RGB(r, g, b));
    }
}

void gui_draw_desktop(void)
{
    if (gui_wallpaper_loaded()) {
        gui_wallpaper_draw();
    } else {
        gui_draw_aurora_background();
    }

    uint32_t wm_fg = gui_wallpaper_loaded() ? FB_RGB(150, 150, 150)
                                            : FB_RGB(110, 116, 132);
    int w = fb_text_width("ZurichOS 0.2.0");
    uint32_t wm_bg = gui_wallpaper_loaded() ? GUI_BAR : FB_RGB(14, 16, 24);
    fb_draw_string(gui_screen_w - 6 - w,
                   gui_screen_h - GUI_TASKBAR_HEIGHT - 22,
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
    uint32_t accent = gui_accent_color();
    uint32_t accent_hi = gui_accent_hi_color();

    fb_fill_rect(0, ty, gui_screen_w, GUI_TASKBAR_HEIGHT, GUI_BAR);
    fb_draw_hline(0, ty, gui_screen_w, GUI_EDGE);

    int start_w = GUI_TASKBAR_START_W;
    int btn_w = GUI_TASKBAR_BTN_W;
    int btn_gap = GUI_TASKBAR_BTN_GAP;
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
                   start_open ? accent : GUI_SURFACE_LIFT);
    gui_draw_text_center(cx, sb_y, start_w, sb_h, "Z", 15,
                         start_open ? FB_COLOR_WHITE : accent_hi,
                         start_open ? accent : GUI_SURFACE_LIFT);

    {
        int vx = 12, vw = 78;
        int vol = gui_audio_muted() ? 0 : gui_audio_volume();
        char vt[10];
        int p = 0;
        if (gui_audio_muted()) {
            const char *m = "MUTE";
            while (*m) vt[p++] = *m++;
        } else {
            vt[p++] = 'V'; vt[p++] = 'O'; vt[p++] = 'L'; vt[p++] = ' ';
            if (vol >= 100) { vt[p++] = '1'; vt[p++] = '0'; vt[p++] = '0'; }
            else if (vol >= 10) { vt[p++] = (char)('0' + vol / 10); vt[p++] = (char)('0' + vol % 10); }
            else vt[p++] = (char)('0' + vol);
            vt[p++] = '%';
        }
        vt[p] = '\0';
        uint32_t vbg = GUI_SURFACE_ALT;
        uint32_t vfg = gui_audio_muted() ? GUI_TEXT_FAINT : GUI_TEXT_DIM;
        gui_fill_round(vx, sb_y, vw, sb_h, r, vbg);
        gui_draw_text_center(vx, sb_y, vw, sb_h, vt, 11, vfg, vbg);
    }

    int abx = cx + start_w + 8;
    for (int i = 0; i < gui_window_count; i++) {
        int wid = gui_window_order[i];
        gui_window_t *w = &gui_windows[wid];
        if (w->id == -1) continue;

        int is_focused = (wid == gui_focused_id);
        int is_minimized = (w->flags & WIN_FLAG_MINIMIZED) != 0;
        uint32_t bg = is_focused ? GUI_SURFACE_LIFT : GUI_SURFACE_ALT;
        gui_fill_round(abx, sb_y, btn_w, sb_h, r, bg);

        if (is_focused) {
            gui_fill_round(abx + 8, ty + sb_h - 5, 16, 3, 2, accent_hi);
        } else if (!is_minimized) {
            gui_fill_round(abx + (btn_w - 4) / 2, ty + sb_h - 4, 4, 2, 2,
                           GUI_TEXT_FAINT);
        }

        char icon[2];
        icon[0] = w->title[0];
        icon[1] = '\0';
        gui_fill_round(abx + 8, sb_y + 5, 18, 18, 5,
                       is_focused ? accent : GUI_SURFACE);
        gui_draw_text_center(abx + 8, sb_y + 5, 18, 18, icon, 12,
                             is_focused ? FB_COLOR_WHITE : GUI_TEXT_DIM,
                             is_focused ? accent : GUI_SURFACE);

        if (gui_settings_get()->taskbar_labels) {
            char label[64];
            int n = 0;
            for (; n < 63 && w->title[n]; n++) label[n] = w->title[n];
            label[n] = '\0';
            while (n > 0 && fb_text_width(label) > btn_w - 34)
                label[--n] = '\0';
            fb_draw_string(abx + 32, sb_y + (sb_h - FB_FONT_HEIGHT) / 2, label,
                           is_focused ? GUI_TEXT : (is_minimized ? GUI_TEXT_FAINT : GUI_TEXT_DIM),
                           bg);
        }
        abx += btn_w + btn_gap;
    }

    char up[16];
    rtc_time_t now;
    char ft[9];
    rtc_get_time(&now);
    rtc_format_time(&now, ft);

    char clock[9];
    int hour = now.hour;
    int hh = hour;
    const char *suffix = "";
    if (!gui_settings_get()->clock_24h) {
        suffix = (hour >= 12) ? "p" : "a";
        hh = hour % 12;
        if (hh == 0) hh = 12;
    }
    clock[0] = (char)('0' + hh / 10);
    clock[1] = (char)('0' + hh % 10);
    clock[2] = ':';
    clock[3] = ft[3];
    clock[4] = ft[4];
    clock[5] = suffix[0];
    clock[6] = '\0';

    memset(up, 0, sizeof(up));
    fmt_uptime(up, sizeof(up));

    int px_up = 13, px_ck = 13;
    int uw = fb_text_width(up);
    int cw = fb_text_width(clock);
    int cpl = 10;
    int clin_w = cw + cpl * 2;
    int cx2 = gui_screen_w - 12 - clin_w;

    if (gui_settings_get()->show_uptime) {
        int uplin_w = uw + cpl * 2;
        int ux = cx2 - 6 - uplin_w;
        gui_fill_round(ux, sb_y, uplin_w, sb_h, r, GUI_SURFACE_ALT);
        gui_draw_text_center(ux, sb_y, uplin_w, sb_h, up, px_up, GUI_TEXT_DIM,
                             GUI_SURFACE_ALT);
    }

    gui_fill_round(cx2, sb_y, clin_w, sb_h, r, GUI_SURFACE_LIFT);
    gui_draw_text_center(cx2, sb_y, clin_w, sb_h, clock, px_ck, GUI_TEXT,
                         GUI_SURFACE_LIFT);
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

    gui_soft_shadow(ax, ay, aw, ah, GUI_PANEL_RADIUS);

    uint32_t win_bg = GUI_COLOR_WINDOW_BG;
    gui_fill_round(ax, ay, aw, ah, GUI_PANEL_RADIUS, win_bg);

    uint32_t bdr = active ? gui_accent_color() : GUI_EDGE;
    gui_draw_round_outline(ax, ay, aw, ah, GUI_PANEL_RADIUS, bdr);

    /* Title bar: rounded at the top, flat where it meets the content. */
    uint32_t title_bg = active ? GUI_SURFACE_LIFT : GUI_SURFACE_ALT;
    gui_fill_round(ax + 1, ay + 1, aw - 2, GUI_TITLEBAR_HEIGHT,
                   GUI_PANEL_RADIUS - 1, title_bg);
    fb_fill_rect(ax + 1, ay + GUI_TITLEBAR_HEIGHT - 6,
                 aw - 2, 6, title_bg);
    fb_draw_hline(ax + 1, ay + GUI_TITLEBAR_HEIGHT, aw - 2, GUI_EDGE);

    if (active)
        fb_draw_hline(ax + GUI_PANEL_RADIUS, ay,
                      aw - 2 * GUI_PANEL_RADIUS, gui_accent_hi_color());

    {
        uint32_t title_fg = active ? GUI_TEXT : GUI_TEXT_DIM;
        int maxw = aw - 3 * 46 - 10;
        if (aw > 160) {
            char tb[64];
            int n = 0;
            for (; n < 63 && w->title[n]; n++) tb[n] = w->title[n];
            tb[n] = '\0';
            while (n > 0 && fb_text_width(tb) > maxw)
                tb[--n] = '\0';
            int tx = ax + 13;
            int ty = ay + (GUI_TITLEBAR_HEIGHT - FB_FONT_HEIGHT) / 2;
            fb_draw_string(tx, ty, tb, title_fg, title_bg);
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
                                     GUI_TEXT_FAINT, title_bg);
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
        if (w->on_paint && cw > 0 && ch > 0) {
            int ox, oy, ow, oh;
            fb_get_clip(&ox, &oy, &ow, &oh);
            fb_set_clip(cx, cy, cw, ch);
            w->on_paint(w->id, cx, cy, cw, ch);
            fb_set_clip(ox, oy, ow, oh);
        }
    }

    if ((w->flags & WIN_FLAG_RESIZABLE) && !(w->flags & WIN_FLAG_MAXIMIZED) && !skip_content) {
        uint32_t gc = GUI_EDGE;
        int rx = ax + aw - 4, ry = ay + ah - 4;
        fb_fill_rect(rx, ry, 2, 2, gc);
        fb_fill_rect(rx - 4, ry, 2, 2, gc);
        fb_fill_rect(rx, ry - 4, 2, 2, gc);
    }
}

#define GUI_MENU_ITEM_H  30
#define GUI_MENU_SEP_H   9
#define GUI_MENU_PAD     6

int gui_menu_height(menu_item_t *items, int count)
{
    int h = GUI_MENU_PAD * 2;
    for (int i = 0; i < count; i++)
        h += items[i].separator ? GUI_MENU_SEP_H : GUI_MENU_ITEM_H;
    return h;
}

int gui_menu_hit_test(menu_item_t *items, int count, int mx, int my)
{
    int y = gui_menu_y + GUI_MENU_PAD;
    for (int i = 0; i < count; i++) {
        int h = items[i].separator ? GUI_MENU_SEP_H : GUI_MENU_ITEM_H;
        if (my >= y && my < y + h) {
            if (items[i].separator || items[i].disabled) return -1;
            if (mx < gui_menu_x || mx >= gui_menu_x + GUI_MENU_W) return -1;
            return i;
        }
        y += h;
    }
    return -1;
}

void gui_draw_icon_art(const uint32_t *art, int x, int y, int size)
{
    framebuffer_t *fb = fb_get_info();
    if (!fb || !fb->back_buffer || !art || size <= 0) return;

    uint32_t *buf = fb->back_buffer;
    uint32_t pitch = fb->pitch >> 2;

    for (int dy = 0; dy < size; dy++) {
        int py = y + dy;
        if (py < 0 || py >= gui_screen_h) continue;

        int sy = (dy * 24) / size;
        for (int dx = 0; dx < size; dx++) {
            int px = x + dx;
            if (px < 0 || px >= gui_screen_w) continue;

            uint32_t c = art[sy * 24 + (dx * 24) / size];
            uint32_t a = c >> 24;
            if (!a) continue;

            uint32_t *p = &buf[py * pitch + px];
            if (a == 255) {
                *p = c;
            } else {
                uint32_t d = *p;
                uint32_t inv = 255 - a;
                uint32_t r = (((c >> 16) & 0xFF) * a +
                              ((d >> 16) & 0xFF) * inv) / 255;
                uint32_t g = (((c >> 8) & 0xFF) * a +
                              ((d >> 8) & 0xFF) * inv) / 255;
                uint32_t b = ((c & 0xFF) * a +
                              (d & 0xFF) * inv) / 255;
                *p = 0xFF000000 | (r << 16) | (g << 8) | b;
            }
        }
    }
    fb_dirty_mark(x, y, size, size);
}

void gui_draw_menu(menu_item_t *items, int count, int mx, int my)
{
    int mh = gui_menu_height(items, count);

    if (mx + GUI_MENU_W > gui_screen_w) mx = gui_screen_w - GUI_MENU_W;
    if (mx < 0) mx = 0;
    if (my + mh > gui_screen_h - GUI_TASKBAR_HEIGHT)
        my = my - mh;
    if (my < 0) my = 0;
    gui_menu_x = mx;
    gui_menu_y = my;

    gui_soft_shadow(mx, my, GUI_MENU_W, mh, GUI_PANEL_RADIUS);
    gui_fill_round(mx, my, GUI_MENU_W, mh, GUI_PANEL_RADIUS, GUI_SURFACE);
    gui_draw_round_outline(mx, my, GUI_MENU_W, mh, GUI_PANEL_RADIUS, GUI_EDGE);
    fb_draw_hline(mx + 10, my + 1, GUI_MENU_W - 20, GUI_SURFACE_LIFT);

    int y = my + GUI_MENU_PAD;
    for (int i = 0; i < count; i++) {
        if (items[i].separator) {
            fb_draw_hline(mx + 12, y + GUI_MENU_SEP_H / 2,
                          GUI_MENU_W - 24, GUI_EDGE);
            y += GUI_MENU_SEP_H;
            continue;
        }

        int hover = (i == gui_menu_hover) && !items[i].disabled;
        uint32_t bg = hover ? GUI_SURFACE_LIFT : GUI_SURFACE;
        uint32_t fg = items[i].disabled ? GUI_TEXT_FAINT
                                       : (hover ? GUI_TEXT : GUI_TEXT_DIM);

        if (hover) {
            gui_fill_round(mx + 4, y + 1, GUI_MENU_W - 8,
                           GUI_MENU_ITEM_H - 2, GUI_PILL_RADIUS, bg);
            gui_fill_round(mx + 6, y + 7, 3, GUI_MENU_ITEM_H - 14, 1,
                           gui_accent_color());
        }

        const char *label = items[i].label;
        int text_x = mx + 22;
        if (gui_menu_active == MENU_START) {
            const uint32_t *art = gui_icon_art(items[i].action);
            if (art)
                gui_draw_icon_art(art, mx + 12,
                                  y + (GUI_MENU_ITEM_H - 20) / 2, 20);
            text_x = mx + 36;
            while (*label == ' ') label++;
        }
        fb_draw_string(text_x, y + (GUI_MENU_ITEM_H - FB_FONT_HEIGHT) / 2,
                       label, fg, bg);
        y += GUI_MENU_ITEM_H;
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
        int wd = fb_text_width(lines[i].text);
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
