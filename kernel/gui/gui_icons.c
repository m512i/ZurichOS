/* ZurichOS GUI - Desktop Icons
 * Static application launchers plus user-created file/folder icons, all on
 * an invisible grid and persisted in /etc/zurich.cfg.
 */

#include <gui/gui.h>
#include <gui/gui_internal.h>
#include <gui/gui_settings.h>
#include <gui/gui_config.h>
#include <drivers/framebuffer.h>
#include <string.h>

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-const-variable"
#include <icons.h>
#pragma GCC diagnostic pop

const uint32_t *gui_icon_art(int action)
{
    switch (action) {
    case ACT_TERMINAL:    return icon_terminal;
    case ACT_FILEMANAGER: return icon_files;
    case ACT_BROWSER:     return icon_browser;
    case ACT_SYSMON:      return icon_system_mon;
    case ACT_SETTINGS:    return icon_settings;
    case ACT_ABOUT:       return icon_about;
    case ACT_DOOM:        return icon_doom;
    case ACT_EDITOR:      return icon_text_editor;
    case ACT_MUSIC:       return icon_music_player;
    default:              return NULL;
    }
}

#define ICON_SIZE       56
#define ICON_LABEL_H    16
#define ICON_TOTAL_H    (ICON_SIZE + ICON_LABEL_H + 6)
#define ICON_SPACING_Y  (ICON_TOTAL_H + 16)
#define ICON_GRID_W     88
#define ICON_GRID_H     96
#define ICON_ORIGIN_X   20
#define ICON_ORIGIN_Y   20
#define MAX_ICONS       32

#define ICON_BG         FB_RGB(26, 28, 36)
#define ICON_BG_SEL     FB_RGB(38, 44, 58)
#define ICON_BORDER     FB_RGB(52, 56, 68)
#define ICON_SEL_BORDER FB_RGB(120, 130, 150)
#define ICON_LABEL_FG   FB_RGB(210, 214, 224)
#define ICON_LABEL_BG   FB_RGB(18, 20, 26)

typedef struct {
    int x, y;
    char label[64];
    int action;
    int active;

    uint32_t glyph_color;
    char glyph_char;

    char path[256];
    int is_dir;
    int dynamic;
} desktop_icon_t;

static desktop_icon_t icons[MAX_ICONS];
static int icon_count = 0;
static int static_icon_count = 0;
static int dragging_icon = -1;
static int drag_ox, drag_oy;
static int selected_icon = -1;
static int icon_was_dragged = 0;

static int snap_value(int v, int origin, int cell)
{
    int n = (v - origin + cell / 2) / cell;
    if (n < 0) n = 0;
    return origin + n * cell;
}

static void make_key(const char *prefix, int idx, const char *suffix,
                     char *out, int max)
{
    int n = 0;
    while (*prefix && n < max - 1) out[n++] = *prefix++;
    char tmp[8];
    int tn = 0;
    if (idx == 0) tmp[tn++] = '0';
    else {
        int v = idx;
        while (v > 0 && tn < (int)sizeof(tmp)) {
            tmp[tn++] = (char)('0' + (v % 10));
            v /= 10;
        }
    }
    while (tn > 0 && n < max - 1) out[n++] = tmp[--tn];
    if (*suffix) {
        if (n < max - 1) out[n++] = '.';
        while (*suffix && n < max - 1) out[n++] = *suffix++;
    }
    out[n] = '\0';
}

static void icon_basename(const char *path, char *out, int max)
{
    const char *base = path;
    for (const char *p = path; *p; p++)
        if (*p == '/' || *p == '\\') base = p + 1;
    strncpy(out, base, max - 1);
    out[max - 1] = '\0';
}

static desktop_icon_t *icon_alloc(int x, int y, const char *label, int action,
                                  uint32_t color, char glyph)
{
    if (icon_count >= MAX_ICONS) return NULL;
    desktop_icon_t *ic = &icons[icon_count++];
    memset(ic, 0, sizeof(*ic));
    ic->x = x;
    ic->y = y;
    strncpy(ic->label, label, sizeof(ic->label) - 1);
    ic->label[sizeof(ic->label) - 1] = '\0';
    ic->action = action;
    ic->active = 1;
    ic->glyph_color = color;
    ic->glyph_char = glyph;
    return ic;
}

static void add_static_grid(int index, const char *label, int action,
                            uint32_t color, char glyph)
{
    int sx = ICON_ORIGIN_X + (index / 4) * ICON_GRID_W;
    int sy = ICON_ORIGIN_Y + (index % 4) * ICON_GRID_H;
    icon_alloc(sx, sy, label, action, color, glyph);
}

static int add_dynamic(int x, int y, const char *label, const char *path,
                       int is_dir)
{
    desktop_icon_t *ic = icon_alloc(x, y, label, ACT_OPEN_PATH,
                                    is_dir ? FB_RGB(120, 190, 240)
                                           : FB_RGB(205, 205, 205),
                                    is_dir ? 'D' : 'T');
    if (!ic) return -1;
    strncpy(ic->path, path, sizeof(ic->path) - 1);
    ic->path[sizeof(ic->path) - 1] = '\0';
    ic->is_dir = is_dir;
    ic->dynamic = 1;
    return icon_count - 1;
}

void gui_icons_save_positions(void)
{
    for (int i = 0; i < static_icon_count; i++) {
        char key[20];
        make_key("icon", i, "x", key, sizeof(key));
        gui_config_set_int(key, icons[i].x);
        make_key("icon", i, "y", key, sizeof(key));
        gui_config_set_int(key, icons[i].y);
    }

    int dyn = icon_count - static_icon_count;
    if (dyn < 0) dyn = 0;
    gui_config_set_int("desk_count", dyn);

    for (int i = 0; i < dyn; i++) {
        int idx = static_icon_count + i;
        char key[24];
        make_key("desk", i, "x", key, sizeof(key));
        gui_config_set_int(key, icons[idx].x);
        make_key("desk", i, "y", key, sizeof(key));
        gui_config_set_int(key, icons[idx].y);
        make_key("desk", i, "dir", key, sizeof(key));
        gui_config_set_int(key, icons[idx].is_dir);
        make_key("desk", i, "path", key, sizeof(key));
        gui_config_set_str(key, icons[idx].path);
        make_key("desk", i, "label", key, sizeof(key));
        gui_config_set_str(key, icons[idx].label);
    }
    gui_config_flush();
}

void gui_icons_snap_index(int idx)
{
    if (idx < 0 || idx >= icon_count) return;
    icons[idx].x = snap_value(icons[idx].x, ICON_ORIGIN_X, ICON_GRID_W);
    icons[idx].y = snap_value(icons[idx].y, ICON_ORIGIN_Y, ICON_GRID_H);
}

void gui_icons_snap_all(void)
{
    for (int i = 0; i < icon_count; i++)
        gui_icons_snap_index(i);
    gui_icons_save_positions();
}

static void icon_clamp(desktop_icon_t *ic)
{
    if (ic->x < 0) ic->x = ICON_ORIGIN_X;
    if (ic->y < 0) ic->y = ICON_ORIGIN_Y;
    if (ic->x + ICON_SIZE > gui_screen_w)
        ic->x = gui_screen_w - ICON_SIZE;
    if (ic->y + ICON_TOTAL_H > gui_screen_h - GUI_TASKBAR_HEIGHT)
        ic->y = gui_screen_h - GUI_TASKBAR_HEIGHT - ICON_TOTAL_H;
    if (ic->x < 0) ic->x = 0;
    if (ic->y < 0) ic->y = 0;
}

void gui_icons_init(void)
{
    icon_count = 0;
    static_icon_count = 0;
    selected_icon = -1;
    dragging_icon = -1;

    add_static_grid(0, "Terminal", ACT_TERMINAL, FB_RGB(150, 210, 255), '>');
    add_static_grid(1, "Files", ACT_FILEMANAGER, FB_RGB(120, 190, 240), 'F');
    add_static_grid(2, "Browser", ACT_BROWSER, FB_RGB(110, 180, 250), 'W');
    add_static_grid(3, "System Mon", ACT_SYSMON, FB_RGB(180, 200, 220), 'S');
    add_static_grid(4, "Settings", ACT_SETTINGS, FB_RGB(170, 150, 240), '*');
    add_static_grid(5, "About", ACT_ABOUT, FB_RGB(190, 190, 190), '?');
    add_static_grid(6, "Doom", ACT_DOOM, FB_RGB(235, 110, 90), 'D');
    add_static_grid(7, "YouTube", ACT_YOUTUBE, FB_RGB(235, 70, 70), 'Y');
    add_static_grid(8, "Text Editor", ACT_EDITOR, FB_RGB(150, 210, 255), 'E');
    add_static_grid(9, "Music", ACT_MUSIC, FB_RGB(120, 240, 180), 'M');

    static_icon_count = icon_count;

    gui_settings_init();
    gui_config_init();

    for (int i = 0; i < static_icon_count; i++) {
        char key[20];
        make_key("icon", i, "x", key, sizeof(key));
        icons[i].x = gui_config_get_int(key, icons[i].x);
        make_key("icon", i, "y", key, sizeof(key));
        icons[i].y = gui_config_get_int(key, icons[i].y);
        if (gui_settings_get()->snap_icons)
            gui_icons_snap_index(i);
        icon_clamp(&icons[i]);
    }

    int dyn = gui_config_get_int("desk_count", 0);
    if (dyn < 0) dyn = 0;
    if (dyn > MAX_ICONS - static_icon_count)
        dyn = MAX_ICONS - static_icon_count;

    for (int i = 0; i < dyn; i++) {
        char key[24];
        char path[256] = {0};
        char label[64] = {0};
        int is_dir = 0;

        make_key("desk", i, "path", key, sizeof(key));
        gui_config_get_str(key, path, sizeof(path));
        if (!path[0]) continue;

        make_key("desk", i, "label", key, sizeof(key));
        gui_config_get_str(key, label, sizeof(label));
        if (!label[0]) icon_basename(path, label, sizeof(label));

        make_key("desk", i, "dir", key, sizeof(key));
        is_dir = gui_config_get_int(key, 0);

        int col = 2 + (i / 6);
        int row = i % 6;
        int dx = ICON_ORIGIN_X + col * ICON_GRID_W;
        int dy = ICON_ORIGIN_Y + row * ICON_GRID_H;
        if (dx + ICON_SIZE > gui_screen_w) {
            col = 2 + (i % 6);
            row = i / 6;
            dx = ICON_ORIGIN_X + col * ICON_GRID_W;
            dy = ICON_ORIGIN_Y + row * ICON_GRID_H;
        }

        make_key("desk", i, "x", key, sizeof(key));
        dx = gui_config_get_int(key, dx);
        make_key("desk", i, "y", key, sizeof(key));
        dy = gui_config_get_int(key, dy);

        int idx = add_dynamic(dx, dy, label, path, is_dir);
        if (idx >= 0) {
            if (gui_settings_get()->snap_icons)
                gui_icons_snap_index(idx);
            icon_clamp(&icons[idx]);
        }
    }
}

int gui_icons_add_file(const char *path, const char *label, int is_dir)
{
    int dyn = icon_count - static_icon_count;
    int col = 2 + (dyn / 6);
    int row = dyn % 6;
    int x = ICON_ORIGIN_X + col * ICON_GRID_W;
    int y = ICON_ORIGIN_Y + row * ICON_GRID_H;
    if (x + ICON_SIZE > gui_screen_w) {
        col = 2 + (dyn % 6);
        row = dyn / 6;
        x = ICON_ORIGIN_X + col * ICON_GRID_W;
        y = ICON_ORIGIN_Y + row * ICON_GRID_H;
    }

    char name[64];
    if (label && label[0]) {
        strncpy(name, label, sizeof(name) - 1);
        name[sizeof(name) - 1] = '\0';
    } else {
        icon_basename(path, name, sizeof(name));
    }

    int idx = add_dynamic(x, y, name, path, is_dir);
    if (idx < 0) return -1;
    if (gui_settings_get()->snap_icons)
        gui_icons_snap_index(idx);
    icon_clamp(&icons[idx]);
    gui_icons_save_positions();
    gui_needs_redraw = 1;
    return idx;
}

const char *gui_icons_path_index(int idx)
{
    if (idx < 0 || idx >= icon_count) return NULL;
    return icons[idx].path;
}

int gui_icons_is_dir_index(int idx)
{
    if (idx < 0 || idx >= icon_count) return 0;
    return icons[idx].is_dir;
}

static void draw_icon_glyph(int x, int y, int w, int h,
                            uint32_t color, char ch)
{
    int ix = x + 8, iy = y + 7;
    int iw = w - 16, ih = h - 14;

    gui_fill_round(ix, iy, iw, ih, 7, FB_RGB(18, 20, 28));
    gui_draw_round_outline(ix, iy, iw, ih, 7, FB_RGB(60, 66, 82));

    int cx = x + (w - FB_FONT_WIDTH) / 2;
    int cy = y + (h - FB_FONT_HEIGHT) / 2;
    fb_draw_char(cx, cy, ch, color, FB_RGB(18, 20, 28));
}

void gui_icons_draw(void)
{
    if (!gui_settings_get()->show_desktop_icons) return;

    for (int i = 0; i < icon_count; i++) {
        if (!icons[i].active) continue;
        desktop_icon_t *ic = &icons[i];

        int sel = (i == selected_icon);
        uint32_t bg = sel ? ICON_BG_SEL : ICON_BG;
        uint32_t border = sel ? gui_accent_hi_color() : ICON_BORDER;

        gui_soft_shadow(ic->x, ic->y, ICON_SIZE, ICON_SIZE, 8);

        const uint32_t *art = gui_icon_art(ic->action);
        if (art) {
            if (sel)
                gui_fill_round(ic->x, ic->y, ICON_SIZE, ICON_SIZE, 9, bg);
            gui_draw_icon_art(art, ic->x, ic->y, ICON_SIZE);
            if (sel)
                gui_draw_round_outline(ic->x, ic->y, ICON_SIZE, ICON_SIZE,
                                       9, border);
        } else {
            gui_fill_round(ic->x, ic->y, ICON_SIZE, ICON_SIZE, 9, bg);
            gui_draw_round_outline(ic->x, ic->y, ICON_SIZE, ICON_SIZE,
                                   9, border);
            draw_icon_glyph(ic->x, ic->y, ICON_SIZE, ICON_SIZE,
                            ic->glyph_color, ic->glyph_char);
        }

        if (gui_settings_get()->icon_labels) {
            char label[64];
            int len = (int)strlen(ic->label);
            if (len > (int)sizeof(label) - 1) len = sizeof(label) - 1;
            memcpy(label, ic->label, (unsigned)len);
            label[len] = '\0';
            while (len > 0 && fb_text_width(label) > ICON_SIZE + 24)
                label[--len] = '\0';

            int label_px = fb_text_width(label);
            int lx = ic->x + (ICON_SIZE - label_px) / 2;
            int ly = ic->y + ICON_SIZE + 4;
            gui_fill_round(lx - 3, ly - 1, label_px + 6, FB_FONT_HEIGHT + 2, 4,
                           ICON_LABEL_BG);
            fb_draw_string(lx, ly, label, ICON_LABEL_FG, ICON_LABEL_BG);
        }
    }
}

static int icon_hit_test(int mx, int my)
{
    if (!gui_settings_get()->show_desktop_icons) return -1;
    for (int i = icon_count - 1; i >= 0; i--) {
        if (!icons[i].active) continue;
        if (mx >= icons[i].x && mx < icons[i].x + ICON_SIZE &&
            my >= icons[i].y && my < icons[i].y + ICON_TOTAL_H) {
            return i;
        }
    }
    return -1;
}

int gui_icons_index_at(int mx, int my)
{
    return icon_hit_test(mx, my);
}

int gui_icons_action_at(int mx, int my)
{
    int i = icon_hit_test(mx, my);
    return (i >= 0) ? icons[i].action : -1;
}

int gui_icons_action_index(int idx)
{
    if (idx < 0 || idx >= icon_count) return -1;
    return icons[idx].action;
}

int gui_icons_mouse(int type, int mx, int my, int btn)
{
    if (!gui_settings_get()->show_desktop_icons) return 0;

    if (type == MOUSE_EVENT_PRESS && btn == MOUSE_BUTTON_LEFT) {
        int hit = icon_hit_test(mx, my);
        if (hit >= 0) {
            if (hit == selected_icon && !icon_was_dragged) {
                selected_icon = -1;
                gui_menu_target_icon = hit;
                gui_icon_activate(icons[hit].action);
                gui_needs_redraw = 1;
                return 1;
            }
            selected_icon = hit;
            dragging_icon = hit;
            icon_was_dragged = 0;
            drag_ox = mx - icons[hit].x;
            drag_oy = my - icons[hit].y;
            gui_needs_redraw = 1;
            return 1;
        }

        if (selected_icon >= 0) {
            selected_icon = -1;
            gui_needs_redraw = 1;
        }
        return 0;
    }

    if (type == MOUSE_EVENT_DRAG && dragging_icon >= 0) {
        icons[dragging_icon].x = mx - drag_ox;
        icons[dragging_icon].y = my - drag_oy;
        icon_was_dragged = 1;
        icon_clamp(&icons[dragging_icon]);
        gui_needs_redraw = 1;
        return 1;
    }

    if (type == MOUSE_EVENT_RELEASE && btn == MOUSE_BUTTON_LEFT) {
        if (dragging_icon >= 0) {
            if (gui_settings_get()->snap_icons)
                gui_icons_snap_index(dragging_icon);
            dragging_icon = -1;
            gui_icons_save_positions();
            gui_needs_redraw = 1;
            return 1;
        }
    }

    return 0;
}
