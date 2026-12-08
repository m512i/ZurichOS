/* ZurichOS GUI - Settings app
 *
 * Small but real control panel: appearance (accent colour, wallpaper),
 * desktop behaviour (icon grid snapping, icon visibility) and clock
 * preferences.  Every change is written through gui_config so it survives
 * a reboot when the FAT32 disk is present.
 */

#include <gui/gui.h>
#include <gui/gui_internal.h>
#include <gui/gui_settings.h>
#include <gui/gui_config.h>
#include <kernel/sysinfo.h>
#include <kernel/smp.h>
#include <mm/pmm.h>
#include <drivers/framebuffer.h>
#include <drivers/sb16.h>
#include <string.h>

static gui_settings_t settings;
static int settings_win = -1;

static const uint32_t accent_palette[GUI_ACCENT_COUNT] = {
    FB_RGB(86, 156, 214),   /* blue   */
    FB_RGB(64, 196, 180),   /* teal   */
    FB_RGB(170, 120, 230),  /* purple */
    FB_RGB(232, 146, 72),   /* orange */
    FB_RGB(112, 200, 112),  /* green  */
    FB_RGB(226, 104, 150),  /* pink   */
};

static const uint32_t accent_hi_palette[GUI_ACCENT_COUNT] = {
    FB_RGB(113, 181, 235),
    FB_RGB(96, 224, 206),
    FB_RGB(198, 152, 248),
    FB_RGB(250, 176, 108),
    FB_RGB(144, 226, 144),
    FB_RGB(248, 140, 180),
};

uint32_t gui_accent_color(void)
{
    int i = settings.accent_index;
    if (i < 0 || i >= GUI_ACCENT_COUNT) i = 0;
    return accent_palette[i];
}

uint32_t gui_accent_hi_color(void)
{
    int i = settings.accent_index;
    if (i < 0 || i >= GUI_ACCENT_COUNT) i = 0;
    return accent_hi_palette[i];
}

void gui_settings_init(void)
{
    gui_config_init();

    settings.accent_index       = gui_config_get_int("accent", 0);
    settings.snap_icons         = gui_config_get_int("snap_icons", 1);
    settings.show_desktop_icons = gui_config_get_int("show_icons", 1);
    settings.icon_labels        = gui_config_get_int("icon_labels", 1);
    settings.wallpaper_mode     = gui_config_get_int("wallpaper", 0);
    settings.clock_24h          = gui_config_get_int("clock_24h", 1);
    settings.show_uptime        = gui_config_get_int("show_uptime", 1);
    settings.taskbar_labels     = gui_config_get_int("taskbar_labels", 1);
    settings.shadows            = gui_config_get_int("shadows", 1);
    settings.audio_volume       = gui_config_get_int("volume", 70);
    settings.audio_muted        = gui_config_get_int("mute", 0);

    if (settings.accent_index < 0 || settings.accent_index >= GUI_ACCENT_COUNT)
        settings.accent_index = 0;
    if (settings.audio_volume < 0) settings.audio_volume = 0;
    if (settings.audio_volume > 100) settings.audio_volume = 100;
    settings.audio_muted = settings.audio_muted ? 1 : 0;

    if (sb16_is_present()) {
        sb16_set_volume(settings.audio_volume);
        sb16_set_muted(settings.audio_muted);
    }
}

gui_settings_t *gui_settings_get(void)
{
    return &settings;
}

void gui_settings_save(void)
{
    gui_config_set_int("accent", settings.accent_index);
    gui_config_set_int("snap_icons", settings.snap_icons);
    gui_config_set_int("show_icons", settings.show_desktop_icons);
    gui_config_set_int("icon_labels", settings.icon_labels);
    gui_config_set_int("wallpaper", settings.wallpaper_mode);
    gui_config_set_int("clock_24h", settings.clock_24h);
    gui_config_set_int("show_uptime", settings.show_uptime);
    gui_config_set_int("taskbar_labels", settings.taskbar_labels);
    gui_config_set_int("shadows", settings.shadows);
    gui_config_set_int("volume", settings.audio_volume);
    gui_config_set_int("mute", settings.audio_muted);
    gui_config_flush();
}

int gui_audio_volume(void)
{
    return settings.audio_volume;
}

void gui_audio_set_volume(int percent)
{
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;
    settings.audio_volume = percent;
    if (sb16_is_present())
        sb16_set_volume(percent);
    gui_taskbar_dirty = 1;
    gui_needs_redraw = 1;
}

int gui_audio_muted(void)
{
    return settings.audio_muted;
}

void gui_audio_set_muted(int muted)
{
    settings.audio_muted = muted ? 1 : 0;
    if (sb16_is_present())
        sb16_set_muted(settings.audio_muted);
    gui_taskbar_dirty = 1;
    gui_needs_redraw = 1;
}

void gui_audio_commit(void)
{
    gui_settings_save();
}

#define AUDIO_WIN_W 300
#define AUDIO_WIN_H 160

static void settings_itoa(uint32_t v, char *buf);

static int audio_win = -1;

static void audio_paint(int win_id, int cx, int cy, int cw, int ch)
{
    (void)win_id;
    int x = cx + 20;
    int y = cy + 14;
    uint32_t bg = GUI_COLOR_WINDOW_BG;
    char num[8];

    fb_fill_rect(cx, cy, cw, ch, bg);
    fb_draw_string(x, y, "Volume", GUI_TEXT, bg);
    y += 30;

    int vol = settings.audio_muted ? 0 : settings.audio_volume;
    int tx = x, tw = cw - 40;
    fb_draw_string(x, y, settings.audio_muted ? "Muted" : "Master",
                   GUI_TEXT_DIM, bg);
    y += 18;
    fb_fill_rect(tx, y, tw, 10, GUI_SURFACE_ALT);
    fb_fill_rect(tx, y, (tw * vol) / 100, 10, gui_accent_color());
    int knob = (tw * vol) / 100 - 5;
    if (knob < 0) knob = 0;
    fb_fill_rect(tx + knob, y - 4, 10, 18, FB_COLOR_WHITE);

    settings_itoa((uint32_t)settings.audio_volume, num);
    fb_draw_string(tx, y + 22, num, GUI_TEXT, bg);
    fb_draw_string(tx + fb_text_width(num), y + 22, "%", GUI_TEXT_DIM, bg);

    int by = cy + AUDIO_WIN_H - 44;
    gui_fill_round(x, by, 130, 28, GUI_PILL_RADIUS,
                   settings.audio_muted ? gui_accent_color() : GUI_SURFACE_ALT);
    gui_draw_round_outline(x, by, 130, 28, GUI_PILL_RADIUS,
                           settings.audio_muted ? gui_accent_hi_color() : GUI_EDGE);
    gui_draw_text_center(x, by, 130, 28,
                         settings.audio_muted ? "Unmute" : "Mute", 13,
                         settings.audio_muted ? FB_COLOR_WHITE : GUI_TEXT,
                         settings.audio_muted ? gui_accent_color() : GUI_SURFACE_ALT);
}

static void audio_mouse(int win_id, int type, int x, int y, int btn)
{
    (void)win_id;
    if (type != MOUSE_EVENT_PRESS || btn != MOUSE_BUTTON_LEFT) return;

    if (y >= 58 && y < 88 && x >= 20 && x < AUDIO_WIN_W - 20) {
        int v = ((x - 20) * 100) / (AUDIO_WIN_W - 40);
        gui_audio_set_volume(v);
        gui_audio_commit();
        return;
    }
    if (y >= AUDIO_WIN_H - 48 && y < AUDIO_WIN_H - 16 &&
        x >= 20 && x < 150) {
        gui_audio_set_muted(!settings.audio_muted);
        gui_audio_commit();
        return;
    }
}

int gui_audio_popup_create(void)
{
    if (audio_win >= 0 && gui_get_window(audio_win)) {
        gui_focus_window(audio_win);
        return audio_win;
    }

    int x = 12;
    int y = gui_screen_h - GUI_TASKBAR_HEIGHT - AUDIO_WIN_H - 42;
    if (y < 30) y = 30;

    int w = gui_create_window("Volume", x, y, AUDIO_WIN_W, AUDIO_WIN_H,
                              WIN_FLAG_CLOSABLE);
    if (w < 0) return -1;

    audio_win = w;
    gui_set_paint_callback(w, audio_paint);
    gui_set_mouse_callback(w, audio_mouse);
    return w;
}

void gui_settings_apply(void)
{
    if (settings.wallpaper_mode == 1) {
        if (gui_wallpaper_load("/disks/hda/WALLPPR.BMP") != 0 &&
            gui_wallpaper_load("/disks/hda/WALLPAPR.BMP") != 0)
            gui_wallpaper_generate();
    } else {
        gui_wallpaper_generate();
    }
    gui_needs_redraw = 1;
}

#define S_WIN_W 580
#define S_WIN_H 700

static void settings_pill(int x, int y, int w, int h, const char *label,
                          int active)
{
    uint32_t bg = active ? gui_accent_color() : GUI_SURFACE_ALT;
    uint32_t fg = active ? FB_COLOR_WHITE : GUI_TEXT_DIM;
    gui_fill_round(x, y, w, h, GUI_PILL_RADIUS, bg);
    gui_draw_round_outline(x, y, w, h, GUI_PILL_RADIUS,
                           active ? gui_accent_hi_color() : GUI_EDGE);
    gui_draw_text_center(x, y, w, h, label, 13, fg, bg);
}

static void settings_button(int x, int y, int w, const char *label)
{
    gui_fill_round(x, y, w, 26, GUI_PILL_RADIUS, GUI_SURFACE_ALT);
    gui_draw_round_outline(x, y, w, 26, GUI_PILL_RADIUS, GUI_EDGE);
    gui_draw_text_center(x, y, w, 26, label, 13, GUI_TEXT, GUI_SURFACE_ALT);
}

static void settings_section(int cx, int y, int cw, const char *title)
{
    fb_draw_string(cx + 18, y, title, gui_accent_hi_color(),
                   GUI_COLOR_WINDOW_BG);
    fb_draw_hline(cx + 18, y + 18, cw - 36, GUI_EDGE);
}

static void settings_toggle_row(int x, int y, const char *label, int value)
{
    fb_draw_string(x, y + 6, label, GUI_TEXT_DIM, GUI_COLOR_WINDOW_BG);
    settings_pill(x + 240, y, 64, 26, value ? "On" : "Off", value);
}

static void settings_itoa(uint32_t v, char *buf)
{
    char tmp[12];
    int n = 0;
    if (v == 0) { buf[0] = '0'; buf[1] = '\0'; return; }
    while (v > 0 && n < 12) { tmp[n++] = (char)('0' + (v % 10)); v /= 10; }
    int o = 0;
    while (n > 0) buf[o++] = tmp[--n];
    buf[o] = '\0';
}

static void settings_paint(int win_id, int cx, int cy, int cw, int ch)
{
    (void)win_id; (void)ch;
    int x = cx + 18;
    int y = cy + 14;

    fb_fill_rect(cx, cy, cw, ch, GUI_COLOR_WINDOW_BG);

    fb_draw_string(x, y, "Settings", GUI_TEXT, GUI_COLOR_WINDOW_BG);
    fb_draw_string(x + 82, y, "ZurichDE", GUI_TEXT_FAINT, GUI_COLOR_WINDOW_BG);
    y += 30;

    settings_section(cx, y, cw, "Appearance");
    y += 30;

    fb_draw_string(x, y + 6, "Accent colour", GUI_TEXT_DIM,
                   GUI_COLOR_WINDOW_BG);
    for (int i = 0; i < GUI_ACCENT_COUNT; i++) {
        int sx = x + 150 + i * 30;
        gui_fill_round(sx, y, 22, 22, 6, accent_palette[i]);
        if (i == settings.accent_index)
            gui_draw_round_outline(sx - 2, y - 2, 26, 26, 8, FB_COLOR_WHITE);
    }
    y += 38;

    fb_draw_string(x, y + 6, "Wallpaper", GUI_TEXT_DIM, GUI_COLOR_WINDOW_BG);
    settings_pill(x + 150, y, 92, 26, "Aurora",
                  settings.wallpaper_mode == 0);
    settings_pill(x + 248, y, 92, 26, "Photo",
                  settings.wallpaper_mode == 1);
    y += 44;

    settings_toggle_row(x, y, "Window shadows", settings.shadows);
    y += 38;

    settings_section(cx, y, cw, "Desktop");
    y += 30;

    settings_toggle_row(x, y, "Snap icons to grid", settings.snap_icons);
    y += 38;

    settings_toggle_row(x, y, "Show desktop icons", settings.show_desktop_icons);
    y += 38;

    settings_toggle_row(x, y, "Icon labels", settings.icon_labels);
    y += 38;

    fb_draw_string(x, y + 6, "Icon grid", GUI_TEXT_DIM, GUI_COLOR_WINDOW_BG);
    settings_button(x + 240, y, 120, "Snap now");
    y += 38;

    settings_section(cx, y, cw, "Taskbar");
    y += 30;

    settings_toggle_row(x, y, "24-hour clock", settings.clock_24h);
    y += 38;

    settings_toggle_row(x, y, "Show uptime", settings.show_uptime);
    y += 38;

    settings_toggle_row(x, y, "Window titles", settings.taskbar_labels);
    y += 38;

    settings_section(cx, y, cw, "Audio");
    y += 30;

    fb_draw_string(x, y + 6, "Master volume", GUI_TEXT_DIM,
                   GUI_COLOR_WINDOW_BG);
    {
        int tx = x + 150;
        int tw = 240;
        char num[8];
        int fill = (settings.audio_volume * tw) / 100;
        fb_fill_rect(tx, y + 7, tw, 8, GUI_SURFACE_ALT);
        fb_fill_rect(tx, y + 7, fill, 8, gui_accent_color());
        fb_fill_rect(tx + fill - 4, y + 3, 8, 16, FB_COLOR_WHITE);
        settings_itoa((uint32_t)settings.audio_volume, num);
        fb_draw_string(tx + tw + 10, y + 2, num, GUI_TEXT,
                       GUI_COLOR_WINDOW_BG);
        fb_draw_string(tx + tw + 10 + fb_text_width(num), y + 2, "%",
                       GUI_TEXT_DIM, GUI_COLOR_WINDOW_BG);
    }
    y += 38;

    settings_toggle_row(x, y, "Mute", settings.audio_muted);
    y += 38;

    fb_draw_string(x, y, "Quick actions", GUI_TEXT_DIM, GUI_COLOR_WINDOW_BG);
    y += 20;
    settings_button(x, y, 110, "SysMon");
    settings_button(x + 120, y, 110, "Files");
    settings_button(x + 240, y, 110, "Terminal");
}

static void settings_mouse(int win_id, int type, int x, int y, int btn)
{
    (void)win_id;
    if (type != MOUSE_EVENT_PRESS || btn != MOUSE_BUTTON_LEFT) return;

    int row_accent_y = 74;
    int row_wall_y   = 112;
    int row_shadow_y = 156;
    int row_snap_y   = 224;
    int row_icons_y  = 262;
    int row_labels_y = 300;
    int row_snapnow_y = 338;
    int row_clock_y  = 406;
    int row_uptime_y = 444;
    int row_tlabels_y = 482;
    int row_audio_y  = 550;
    int row_mute_y   = 588;
    int row_actions_y = 646;

    if (y >= row_accent_y && y < row_accent_y + 26) {
        for (int i = 0; i < GUI_ACCENT_COUNT; i++) {
            int sx = 168 + i * 30;
            if (x >= sx - 4 && x < sx + 26) {
                settings.accent_index = i;
                gui_settings_save();
                if (settings.wallpaper_mode == 0)
                    gui_settings_apply();
                gui_needs_redraw = 1;
                return;
            }
        }
    }

    if (y >= row_wall_y && y < row_wall_y + 26) {
        if (x >= 168 && x < 260) {
            settings.wallpaper_mode = 0;
            gui_settings_save();
            gui_settings_apply();
            gui_needs_redraw = 1;
            return;
        }
        if (x >= 266 && x < 358) {
            settings.wallpaper_mode = 1;
            gui_settings_save();
            gui_settings_apply();
            gui_needs_redraw = 1;
            return;
        }
    }

    if (y >= row_shadow_y && y < row_shadow_y + 26 && x >= 258 && x < 322) {
        settings.shadows = !settings.shadows;
        gui_settings_save();
        gui_needs_redraw = 1;
        return;
    }

    if (y >= row_snap_y && y < row_snap_y + 26 && x >= 258 && x < 322) {
        settings.snap_icons = !settings.snap_icons;
        gui_settings_save();
        extern void gui_icons_snap_all(void);
        if (settings.snap_icons) gui_icons_snap_all();
        gui_needs_redraw = 1;
        return;
    }

    if (y >= row_icons_y && y < row_icons_y + 26 && x >= 258 && x < 322) {
        settings.show_desktop_icons = !settings.show_desktop_icons;
        gui_settings_save();
        gui_needs_redraw = 1;
        return;
    }

    if (y >= row_labels_y && y < row_labels_y + 26 && x >= 258 && x < 322) {
        settings.icon_labels = !settings.icon_labels;
        gui_settings_save();
        gui_needs_redraw = 1;
        return;
    }

    if (y >= row_snapnow_y && y < row_snapnow_y + 26 &&
        x >= 258 && x < 378) {
        extern void gui_icons_snap_all(void);
        gui_icons_snap_all();
        gui_needs_redraw = 1;
        return;
    }

    if (y >= row_clock_y && y < row_clock_y + 26 && x >= 258 && x < 322) {
        settings.clock_24h = !settings.clock_24h;
        gui_settings_save();
        gui_needs_redraw = 1;
        return;
    }

    if (y >= row_uptime_y && y < row_uptime_y + 26 && x >= 258 && x < 322) {
        settings.show_uptime = !settings.show_uptime;
        gui_settings_save();
        gui_needs_redraw = 1;
        return;
    }

    if (y >= row_tlabels_y && y < row_tlabels_y + 26 && x >= 258 && x < 322) {
        settings.taskbar_labels = !settings.taskbar_labels;
        gui_settings_save();
        gui_needs_redraw = 1;
        return;
    }

    if (y >= row_audio_y && y < row_audio_y + 26 && x >= 168 && x < 408) {
        gui_audio_set_volume(((x - 168) * 100) / 240);
        gui_audio_commit();
        return;
    }

    if (y >= row_mute_y && y < row_mute_y + 26 && x >= 258 && x < 322) {
        gui_audio_set_muted(!settings.audio_muted);
        gui_audio_commit();
        return;
    }

    if (y >= row_actions_y && y < row_actions_y + 26) {
        if (x >= 18 && x < 128) {
            gui_sysmon_create();
            gui_needs_redraw = 1;
            return;
        }
        if (x >= 138 && x < 248) {
            gui_filemanager_create();
            gui_needs_redraw = 1;
            return;
        }
        if (x >= 258 && x < 368) {
            gui_terminal_create(80, 40, 0, 0);
            gui_needs_redraw = 1;
            return;
        }
    }
}

int gui_settings_create(void)
{
    if (settings_win >= 0 && gui_get_window(settings_win)) {
        gui_focus_window(settings_win);
        return settings_win;
    }

    int w = gui_create_window("Settings", 220, 20, S_WIN_W, S_WIN_H,
                              WIN_FLAG_CLOSABLE | WIN_FLAG_RESIZABLE);
    if (w < 0) return -1;

    settings_win = w;
    gui_set_paint_callback(w, settings_paint);
    gui_set_mouse_callback(w, settings_mouse);
    return w;
}
