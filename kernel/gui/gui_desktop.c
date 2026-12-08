/* ZurichOS GUI - Desktop, Events, Main Loop
 * Start menu, context menu, event dispatch, gui_run
 */

#include <gui/gui_internal.h>
#include <gui/gui_cursor.h>
#include <gui/gui_settings.h>
#include <browser/browser.h>
#include <drivers/wav.h>
#include <drivers/ac97.h>
#include <drivers/pit.h>
#include <kernel/elf.h>
#include <fs/vfs.h>
#include <net/net.h>


int gui_menu_active = 0;
int gui_menu_x = 0, gui_menu_y = 0;
int gui_menu_hover = -1;
int gui_menu_target_win = -1;
int gui_menu_target_icon = -1;
static int next_term_x = 120, next_term_y = 60;

static int desktop_dialog = 0;
static char desktop_name[32];
static int desktop_name_len = 0;
static void gui_draw_desktop_dialog(void);
static void desktop_dialog_rect(int *x, int *y, int *w, int *h);
static void gui_restore_old_cursor(void);
static void gui_mark_region(int x, int y, int w, int h);

static menu_item_t start_items[] = {
    {"  Terminal", ACT_TERMINAL, 0, 0},
    {"  File Manager", ACT_FILEMANAGER, 0, 0},
    {"  Browser", ACT_BROWSER, 0, 0},
    {"  ZurichTube", ACT_YOUTUBE, 0, 0},
    {"  Music Player", ACT_MUSIC, 0, 0},
    {"  Text Editor", ACT_EDITOR, 0, 0},
    {"  System Monitor", ACT_SYSMON, 0, 0},
    {"  Settings", ACT_SETTINGS, 0, 0},
    {"", 0, 0, 1},
    {"  About ZurichOS", ACT_ABOUT, 0, 0},
    {"  Log Out", ACT_LOGOUT, 0, 0},
};
#define START_ITEM_COUNT ((int)(sizeof(start_items) / sizeof(start_items[0])))

static menu_item_t ctx_items[] = {
    {"  New Terminal", ACT_TERMINAL, 0, 0},
    {"  File Manager", ACT_FILEMANAGER, 0, 0},
    {"  Browser", ACT_BROWSER, 0, 0},
    {"  ZurichTube", ACT_YOUTUBE, 0, 0},
    {"  Music Player", ACT_MUSIC, 0, 0},
    {"  Text Editor", ACT_EDITOR, 0, 0},
    {"  System Monitor", ACT_SYSMON, 0, 0},
    {"  Settings", ACT_SETTINGS, 0, 0},
    {"", 0, 0, 1},
    {"  New Folder", ACT_NEW_FOLDER, 0, 0},
    {"  New File", ACT_NEW_FILE, 0, 0},
    {"  Change Wallpaper", ACT_WALLPAPER, 0, 0},
    {"", 0, 0, 1},
    {"  About ZurichOS", ACT_ABOUT, 0, 0},
};
#define CTX_ITEM_COUNT ((int)(sizeof(ctx_items) / sizeof(ctx_items[0])))

static menu_item_t window_items[] = {
    {"  Restore", ACT_RESTORE_WIN, 0, 0},
    {"  Minimize", ACT_MINIMIZE_WIN, 0, 0},
    {"  Maximize / Restore", ACT_MAXIMIZE_WIN, 0, 0},
    {"", 0, 0, 1},
    {"  Close Window", ACT_CLOSE_WIN, 0, 0},
};
#define WINDOW_ITEM_COUNT ((int)(sizeof(window_items) / sizeof(window_items[0])))

static menu_item_t icon_items[] = {
    {"  Open", ACT_ICON_OPEN, 0, 0},
    {"  Snap to Grid", ACT_ICON_SNAP, 0, 0},
    {"  Settings...", ACT_ICON_PROPS, 0, 0},
};
#define ICON_ITEM_COUNT ((int)(sizeof(icon_items) / sizeof(icon_items[0])))

static menu_item_t *active_menu_items(int *count)
{
    switch (gui_menu_active) {
    case MENU_START:   *count = START_ITEM_COUNT;  return start_items;
    case MENU_CONTEXT: *count = CTX_ITEM_COUNT;    return ctx_items;
    case MENU_WINDOW:  *count = WINDOW_ITEM_COUNT; return window_items;
    case MENU_ICON:    *count = ICON_ITEM_COUNT;   return icon_items;
    default:           *count = 0;                 return NULL;
    }
}

static void gui_menu_rect(int *x, int *y, int *w, int *h)
{
    int count = 0;
    menu_item_t *items = active_menu_items(&count);
    if (!items || count <= 0) { *x = *y = *w = *h = 0; return; }

    int mw = GUI_MENU_W;
    int mh = gui_menu_height(items, count);
    int mx = gui_menu_x, my = gui_menu_y;

    if (gui_menu_active == MENU_START) {
        int sm_n = 0;
        for (int i = 0; i < gui_window_count; i++)
            if (gui_windows[gui_window_order[i]].id != -1) sm_n++;
        int sm_cw = GUI_TASKBAR_START_W +
                    (sm_n > 0 ? 8 + sm_n * (GUI_TASKBAR_BTN_W + GUI_TASKBAR_BTN_GAP) : 0);
        mx = (gui_screen_w - sm_cw) / 2;
        my = gui_screen_h - GUI_TASKBAR_HEIGHT - mh;
    } else {
        if (mx + mw > gui_screen_w) mx = gui_screen_w - mw;
        if (my + mh > gui_screen_h - GUI_TASKBAR_HEIGHT) my = my - mh;
        if (mx < 0) mx = 0;
        if (my < 0) my = 0;
    }

    *x = mx; *y = my; *w = mw; *h = mh;
}

static void gui_mark_menu_region(void)
{
    int x, y, w, h;
    gui_menu_rect(&x, &y, &w, &h);
    if (w > 0 && h > 0) gui_mark_region(x, y, w, h);
}



static int prev_cx = -1, prev_cy = -1;
static int prev_hot_x = 0, prev_hot_y = 0;

static void gui_draw_desktop_dialog(void)
{
    if (!desktop_dialog) return;

    int x, y, w, h;
    desktop_dialog_rect(&x, &y, &w, &h);

    gui_soft_shadow(x, y, w, h, GUI_PANEL_RADIUS);
    gui_fill_round(x, y, w, h, GUI_PANEL_RADIUS, GUI_SURFACE);
    gui_draw_round_outline(x, y, w, h, GUI_PANEL_RADIUS, gui_accent_color());

    const char *title = (desktop_dialog == 1) ? "New Folder" : "New File";
    fb_draw_string(x + 18, y + 16, title, GUI_TEXT, GUI_SURFACE);
    fb_draw_string(x + 18, y + 40, "Name (FAT 8.3):", GUI_TEXT_DIM, GUI_SURFACE);

    gui_fill_round(x + 18, y + 58, w - 36, 28, 6, GUI_SURFACE_ALT);
    gui_draw_round_outline(x + 18, y + 58, w - 36, 28, 6, GUI_EDGE);
    fb_draw_string(x + 26, y + 64, desktop_name, GUI_TEXT, GUI_SURFACE_ALT);
    gui_fill_round(x + 26 + fb_text_width(desktop_name), y + 64,
                   2, FB_FONT_HEIGHT, 1, gui_accent_hi_color());

    fb_draw_string(x + 18, y + 94,
                   "Enter = Create    Esc = Cancel",
                   GUI_TEXT_FAINT, GUI_SURFACE);

    gui_fill_round(x + w - 180, y + h - 40, 72, 26, 6, gui_accent_color());
    gui_draw_text_center(x + w - 180, y + h - 40, 72, 26, "Create", 13,
                         FB_COLOR_WHITE, gui_accent_color());
    gui_fill_round(x + w - 98, y + h - 40, 72, 26, 6, GUI_SURFACE_ALT);
    gui_draw_round_outline(x + w - 98, y + h - 40, 72, 26, 6, GUI_EDGE);
    gui_draw_text_center(x + w - 98, y + h - 40, 72, 26, "Cancel", 13,
                         GUI_TEXT_DIM, GUI_SURFACE_ALT);
}

static int region_dirty = 0;
static int region_x, region_y, region_w, region_h;

static void gui_mark_region(int x, int y, int w, int h)
{
    if (w <= 0 || h <= 0) return;
    if (!region_dirty) {
        region_x = x; region_y = y; region_w = w; region_h = h;
        region_dirty = 1;
        return;
    }
    int x1 = (x < region_x) ? x : region_x;
    int y1 = (y < region_y) ? y : region_y;
    int x2 = (x + w > region_x + region_w) ? x + w : region_x + region_w;
    int y2 = (y + h > region_y + region_h) ? y + h : region_y + region_h;
    region_x = x1; region_y = y1; region_w = x2 - x1; region_h = y2 - y1;
}

static void gui_compose_all(void)
{
    int cx, cy, cw, ch;
    fb_get_clip(&cx, &cy, &cw, &ch);

    gui_draw_desktop();
    gui_icons_draw();

    for (int i = 0; i < gui_window_count; i++) {
        int wid = gui_window_order[i];
        gui_window_t *w = &gui_windows[wid];
        if (w->id == -1) continue;
        if (w->x + w->w <= cx || w->x >= cx + cw ||
            w->y + w->h <= cy || w->y >= cy + ch)
            continue;
        gui_draw_window(w);
    }

    gui_draw_taskbar();

    if (gui_menu_active != MENU_NONE) {
        int item_count = 0;
        menu_item_t *items = active_menu_items(&item_count);
        if (items && item_count > 0) {
            int mx = gui_menu_x, my = gui_menu_y;
            if (gui_menu_active == MENU_START) {
                int sm_h = gui_menu_height(items, item_count);
                my = gui_screen_h - GUI_TASKBAR_HEIGHT - sm_h;
                int sm_n = 0;
                for (int ii = 0; ii < gui_window_count; ii++)
                    if (gui_windows[gui_window_order[ii]].id != -1) sm_n++;
                int sm_cw = GUI_TASKBAR_START_W +
                            (sm_n > 0 ? 8 + sm_n * (GUI_TASKBAR_BTN_W + GUI_TASKBAR_BTN_GAP) : 0);
                mx = (gui_screen_w - sm_cw) / 2;
            }
            gui_draw_menu(items, item_count, mx, my);
        }
    }

    gui_notify_draw();
    gui_draw_desktop_dialog();
}

void gui_redraw_all(void)
{
    fb_reset_clip();
    gui_compose_all();

    {
        mouse_state_t *ms = mouse_get_state();
        const cursor_def_t *cur = gui_cursor_get_current();
        prev_cx = ms->x;
        prev_cy = ms->y;
        prev_hot_x = cur->hot_x;
        prev_hot_y = cur->hot_y;
    }

    gui_needs_redraw = 0;
    gui_cursor_dirty = 0;
    gui_user_dirty_win = -1;
    gui_taskbar_dirty = 0;
    region_dirty = 0;
}

static void gui_redraw_region(int rx, int ry, int rw, int rh)
{
    if (rw <= 0 || rh <= 0) return;

    int ox, oy, ow, oh;
    fb_get_clip(&ox, &oy, &ow, &oh);
    fb_set_clip(rx, ry, rw, rh);
    gui_compose_all();
    fb_set_clip(ox, oy, ow, oh);

    gui_restore_old_cursor();
    fb_copy_rect(rx, ry, rw, rh);

    framebuffer_t *fb = fb_get_info();
    if (fb && fb->addr) {
        mouse_state_t *ms = mouse_get_state();
        const cursor_def_t *cur = gui_cursor_get_current();
        gui_cursor_draw(fb->addr, fb->pitch, ms->x, ms->y,
                        (int)fb->width, (int)fb->height);
        prev_cx = ms->x;
        prev_cy = ms->y;
        prev_hot_x = cur->hot_x;
        prev_hot_y = cur->hot_y;
    }
    gui_cursor_dirty = 0;
}

int gui_redraw_window_region(int win_id)
{
    gui_window_t *w = gui_get_window(win_id);
    if (!w) return 0;
    if (!(w->flags & WIN_FLAG_VISIBLE) || (w->flags & WIN_FLAG_MINIMIZED))
        return 0;
    if (w->anim_type != ANIM_NONE) return 0;
    if (w->flags & (WIN_FLAG_DRAGGING | WIN_FLAG_RESIZING)) return 0;
    if (desktop_dialog) return 0;
    if (gui_menu_active != MENU_NONE) return 0;
    if (gui_notify_has_active()) {
        int nx = gui_screen_w - 260 - 10;
        int ny = 10;
        int nw = 260;
        int nh = 4 * 54;
        int overlap = !(w->x + w->w <= nx || w->x >= nx + nw ||
                        w->y + w->h <= ny || w->y >= ny + nh);
        if (overlap) return 0;
    }

    int top = -1;
    for (int i = gui_window_count - 1; i >= 0; i--) {
        int wid = gui_window_order[i];
        gui_window_t *ww = &gui_windows[wid];
        if (ww->id != -1 && (ww->flags & WIN_FLAG_VISIBLE) &&
            !(ww->flags & WIN_FLAG_MINIMIZED)) {
            top = wid;
            break;
        }
    }
    if (top != win_id) return 0;

    int ox, oy, ow, oh;
    fb_get_clip(&ox, &oy, &ow, &oh);
    fb_set_clip(w->x, w->y, w->w, w->h);
    gui_draw_window(w);
    fb_set_clip(ox, oy, ow, oh);

    gui_restore_old_cursor();
    fb_copy_rect(w->x, w->y, w->w, w->h);

    framebuffer_t *fb = fb_get_info();
    if (fb && fb->addr) {
        mouse_state_t *ms = mouse_get_state();
        const cursor_def_t *cur = gui_cursor_get_current();
        gui_cursor_draw(fb->addr, fb->pitch, ms->x, ms->y,
                        (int)fb->width, (int)fb->height);
        prev_cx = ms->x;
        prev_cy = ms->y;
        prev_hot_x = cur->hot_x;
        prev_hot_y = cur->hot_y;
    }
    gui_cursor_dirty = 0;
    return 1;
}


static void gui_restore_old_cursor(void)
{
    if (prev_cx < 0) return;
    framebuffer_t *fb = fb_get_info();
    if (!fb || !fb->back_buffer || fb->back_buffer == fb->addr) return;

    int ox = prev_cx - prev_hot_x;
    int oy = prev_cy - prev_hot_y;
    uint32_t stride = fb->pitch >> 2;

    for (int dy = 0; dy < CURSOR_H; dy++) {
        int py = oy + dy;
        if (py < 0 || py >= (int)fb->height) continue;
        int sx = ox, cw = CURSOR_W;
        if (sx < 0) { cw += sx; sx = 0; }
        if (sx + cw > (int)fb->width) cw = (int)fb->width - sx;
        if (cw > 0)
            memcpy(&fb->addr[py * stride + sx],
                   &fb->back_buffer[py * stride + sx], (uint32_t)cw * 4);
    }
}

void gui_redraw_cursor_only(void)
{
    mouse_state_t *ms = mouse_get_state();
    int nx = ms->x, ny = ms->y;


    {
        const cursor_def_t *cur = gui_cursor_get_current();
        if (nx == prev_cx && ny == prev_cy &&
            cur->hot_x == prev_hot_x && cur->hot_y == prev_hot_y) {
            gui_cursor_dirty = 0;
            return;
        }
    }

    framebuffer_t *fb = fb_get_info();
    if (!fb || !fb->back_buffer || fb->back_buffer == fb->addr) {

        gui_needs_redraw = 1;
        gui_cursor_dirty = 0;
        return;
    }


    gui_restore_old_cursor();

    gui_cursor_draw(fb->addr, fb->pitch, nx, ny, (int)fb->width, (int)fb->height);

    {
        const cursor_def_t *cur = gui_cursor_get_current();
        prev_cx = nx;
        prev_cy = ny;
        prev_hot_x = cur->hot_x;
        prev_hot_y = cur->hot_y;
    }
    gui_cursor_dirty = 0;
}



static void desktop_dialog_rect(int *x, int *y, int *w, int *h)
{
    *w = 380;
    *h = 170;
    *x = (gui_screen_w - *w) / 2;
    *y = (gui_screen_h - GUI_TASKBAR_HEIGHT - *h) / 2;
    if (*y < 40) *y = 40;
}

static void desktop_open_create_dialog(int is_dir)
{
    desktop_dialog = is_dir ? 1 : 2;
    desktop_name[0] = '\0';
    desktop_name_len = 0;
    gui_needs_redraw = 1;
}

static void desktop_sanitize_name(const char *in, char *out, int max)
{
    int oi = 0;
    int seen_dot = 0;
    int main_len = 0, ext_len = 0;

    while (*in == ' ') in++;
    while (*in && oi < max - 1) {
        char c = *in++;
        if (c == ' ' || c == '\\' || c == '/') c = '_';
        if (c == '.') {
            if (seen_dot) continue;
            seen_dot = 1;
            out[oi++] = '.';
            continue;
        }
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
              (c >= '0' && c <= '9') || c == '_' || c == '-'))
            continue;
        if (!seen_dot) {
            if (main_len >= 8) continue;
            main_len++;
        } else {
            if (ext_len >= 3) continue;
            ext_len++;
        }
        out[oi++] = c;
    }
    out[oi] = '\0';
    if (out[0] == '\0' || out[0] == '.')
        strcpy(out, "NEW");
}

static int desktop_create_named_item(int is_dir, const char *raw)
{
    char name[16];
    desktop_sanitize_name(raw, name, sizeof(name));

    const char *dirpath = "/home/user/desktop";
    vfs_node_t *desk = vfs_lookup(dirpath);
    if (!desk) {
        vfs_mkdir(dirpath);
        desk = vfs_lookup(dirpath);
    }
    if (!desk) {
        dirpath = "/desktop";
        vfs_mkdir(dirpath);
        desk = vfs_lookup(dirpath);
    }
    if (!desk) {
        gui_notify("Desktop", "No writable desktop folder");
        return -1;
    }

    if (vfs_finddir(desk, name)) {
        gui_notify("Desktop", "That name already exists");
        return -1;
    }

    if (vfs_create(desk, name, is_dir ? VFS_DIRECTORY : VFS_FILE) != 0) {
        gui_notify("Desktop", "Could not create item");
        return -1;
    }

    char path[256];
    strncpy(path, dirpath, sizeof(path) - 1);
    path[sizeof(path) - 1] = '\0';
    strcat(path, "/");
    strcat(path, name);

    gui_icons_add_file(path, name, is_dir);

    char msg[80];
    strcpy(msg, is_dir ? "Created folder " : "Created file ");
    strcat(msg, name);
    gui_notify("Desktop", msg);
    return 0;
}

static void window_minimize(int wid)
{
    gui_window_t *w = gui_get_window(wid);
    if (!w || w->anim_type != ANIM_NONE) return;
    int tbx = gui_screen_w / 2, tby = gui_screen_h - GUI_TASKBAR_HEIGHT / 2;
    gui_anim_start(wid, ANIM_MINIMIZE, w->x, w->y, w->w, w->h,
                   tbx - 20, tby - 10, 40, 20);
}

static void window_restore(int wid)
{
    gui_window_t *w = gui_get_window(wid);
    if (!w) return;
    if (w->flags & WIN_FLAG_MINIMIZED) {
        int tbx = gui_screen_w / 2, tby = gui_screen_h - GUI_TASKBAR_HEIGHT / 2;
        gui_anim_start(wid, ANIM_RESTORE, tbx - 20, tby - 10, 40, 20,
                       w->x, w->y, w->w, w->h);
    }
    gui_focus_window(wid);
}

static void window_maximize(int wid)
{
    gui_window_t *w = gui_get_window(wid);
    if (!w || w->anim_type != ANIM_NONE) return;
    if (w->flags & WIN_FLAG_MAXIMIZED) {
        gui_anim_start(wid, ANIM_UNMAXIMIZE, w->x, w->y, w->w, w->h,
                       w->saved_x, w->saved_y, w->saved_w, w->saved_h);
    } else {
        w->saved_x = w->x; w->saved_y = w->y;
        w->saved_w = w->w; w->saved_h = w->h;
        gui_anim_start(wid, ANIM_MAXIMIZE, w->x, w->y, w->w, w->h,
                       0, 0, gui_screen_w, gui_screen_h - GUI_TASKBAR_HEIGHT);
    }
}

static void do_menu_action(int action)
{
    gui_menu_active = MENU_NONE;

    switch (action) {
    case ACT_TERMINAL:
        gui_terminal_create(next_term_x, next_term_y, 0, 0);
        next_term_x += 30;
        next_term_y += 30;
        if (next_term_x > 400) next_term_x = 80;
        if (next_term_y > 300) next_term_y = 40;
        break;
    case ACT_ABOUT: {
        int w = gui_create_window("About ZurichOS", 300, 200, 300, 180,
                                   WIN_FLAG_CLOSABLE | WIN_FLAG_RESIZABLE);
        if (w >= 0) gui_set_paint_callback(w, gui_about_paint);
        break;
    }
    case ACT_SYSMON:
        gui_sysmon_create();
        break;
    case ACT_FILEMANAGER:
        gui_filemanager_create();
        break;
    case ACT_EDITOR:
        gui_editor_create(NULL);
        break;
    case ACT_BROWSER: {
        /* The browser is a Ring-3 app now.  Keep the old kernel window as a
         * fallback only when the user-mode binary is not installed. */
        user_process_t *proc = elf_load_from_file("/bin/browser");
        if (!proc) proc = elf_load_from_file("/disks/hda/bin/browser");
        if (proc) elf_execute(proc);
        else gui_browser_create();
        break;
    }
    case ACT_SETTINGS:
        gui_settings_create();
        break;
    case ACT_NEW_FOLDER:
        desktop_open_create_dialog(1);
        break;
    case ACT_NEW_FILE:
        desktop_open_create_dialog(0);
        break;
    case ACT_WALLPAPER: {
        gui_settings_t *s = gui_settings_get();
        s->wallpaper_mode = (s->wallpaper_mode == 0) ? 1 : 0;
        gui_settings_save();
        gui_settings_apply();
        gui_notify("Wallpaper", s->wallpaper_mode ? "Photo" : "Aurora");
        break;
    }
    case ACT_MINIMIZE_WIN:
        window_minimize(gui_menu_target_win);
        break;
    case ACT_RESTORE_WIN:
        window_restore(gui_menu_target_win);
        break;
    case ACT_MAXIMIZE_WIN:
        window_maximize(gui_menu_target_win);
        break;
    case ACT_CLOSE_WIN:
        gui_destroy_window(gui_menu_target_win);
        break;
    case ACT_ICON_OPEN: {
        int icon_action = gui_icons_action_index(gui_menu_target_icon);
        if (icon_action >= 0) gui_icon_activate(icon_action);
        break;
    }
    case ACT_ICON_SNAP:
        gui_icons_snap_index(gui_menu_target_icon);
        gui_icons_save_positions();
        break;
    case ACT_ICON_PROPS:
        gui_settings_create();
        break;
    case ACT_OPEN_PATH: {
        const char *path = gui_icons_path_index(gui_menu_target_icon);
        if (!path || !path[0]) break;

        if (gui_icons_is_dir_index(gui_menu_target_icon)) {
            gui_filemanager_create_at(path);
            break;
        }

        vfs_node_t *node = vfs_lookup(path);
        if (!node) {
            gui_notify("Desktop", "File no longer exists");
            break;
        }

        uint8_t magic[4];
        if (vfs_read(node, 0, 4, magic) == 4 &&
            magic[0] == 0x7F && magic[1] == 'E' &&
            magic[2] == 'L' && magic[3] == 'F') {
            user_process_t *proc = elf_load_from_file(path);
            if (proc) elf_execute(proc);
            else gui_notify("Desktop", "Could not load executable");
        } else {
            gui_editor_create(path);
        }
        break;
    }
    case ACT_MUSIC: {
        user_process_t *proc = elf_load_from_file("/bin/music");
        if (!proc) proc = elf_load_from_file("/disks/hda/bin/music");
        if (!proc) {
            gui_notify("Music Player", "music executable not found");
            break;
        }
        elf_execute(proc);
        break;
    }
    case ACT_YOUTUBE: {
        user_process_t *proc = elf_load_from_file("/bin/youtube");
        if (!proc) proc = elf_load_from_file("/disks/hda/bin/youtube");
        if (!proc) {
            gui_notify("ZurichTube", "youtube executable not found");
            break;
        }
        elf_execute(proc);
        break;
    }
    case ACT_DOOM: {
        /* Launch the game the same way the file manager runs an executable:
         * elf_execute() runs it as a preemptable ring-3 task and returns
         * when the process exits; Doom's sys_exit hands the desktop back. */
        user_process_t *proc = elf_load_from_file("/bin/doom");
        if (!proc) proc = elf_load_from_file("/disks/hda/bin/doom");
        if (!proc) {
            gui_notify("Doom", "Doom executable not found");
            break;
        }
        elf_execute(proc);
        break;
    }
    case ACT_LOGOUT:
        gui_running = 0;
        break;
    }
    gui_needs_redraw = 1;
}

void gui_icon_activate(int action)
{
    do_menu_action(action);
}



static int dragging_win = -1;
static int resizing_win = -1;

void gui_desktop_reset_ui(void)
{
    desktop_dialog = 0;
    desktop_name[0] = '\0';
    desktop_name_len = 0;
    dragging_win = -1;
    resizing_win = -1;
    gui_menu_active = MENU_NONE;
    gui_menu_hover = -1;
    gui_menu_target_win = -1;
    gui_menu_target_icon = -1;
}

void gui_handle_mouse(mouse_event_t *ev)
{
    int mx = ev->x, my = ev->y;

    if (desktop_dialog) {
        int dx, dy, dw, dh;
        desktop_dialog_rect(&dx, &dy, &dw, &dh);
        if (ev->type == MOUSE_EVENT_PRESS &&
            ev->button == MOUSE_BUTTON_LEFT) {
            if (gui_point_in_rect(mx, my, dx + dw - 180, dy + dh - 40, 72, 26)) {
                int is_dir = (desktop_dialog == 1);
                if (desktop_create_named_item(is_dir, desktop_name) == 0)
                    desktop_dialog = 0;
            } else if (gui_point_in_rect(mx, my, dx + dw - 98,
                                         dy + dh - 40, 72, 26)) {
                desktop_dialog = 0;
            }
            gui_needs_redraw = 1;
        }
        return;
    }


    if (ev->type == MOUSE_EVENT_PRESS && ev->button == MOUSE_BUTTON_LEFT) {

        if (gui_notify_click(mx, my)) return;


        if (gui_menu_active != MENU_NONE) {
            int item_count = 0;
            menu_item_t *items = active_menu_items(&item_count);
            int idx = items ? gui_menu_hit_test(items, item_count, mx, my) : -1;
            if (idx >= 0) {
                do_menu_action(items[idx].action);
                return;
            }
            gui_mark_menu_region();
            gui_menu_active = MENU_NONE;
            return;
        }


        if (my >= gui_screen_h - GUI_TASKBAR_HEIGHT) {

            if (mx >= 12 && mx < 90) {
                gui_audio_popup_create();
                gui_needs_redraw = 1;
                return;
            }

            int start_w = GUI_TASKBAR_START_W;
            int btn_w = GUI_TASKBAR_BTN_W;
            int btn_gap = GUI_TASKBAR_BTN_GAP;
            int n_btns = 0;
            for (int ii = 0; ii < gui_window_count; ii++)
                if (gui_windows[gui_window_order[ii]].id != -1) n_btns++;
            int center_w = start_w + (n_btns > 0 ? 8 + n_btns * (btn_w + btn_gap) : 0);
            int tb_cx = (gui_screen_w - center_w) / 2;
            int tb_sy = gui_screen_h - GUI_TASKBAR_HEIGHT + 6;
            int tb_sh = GUI_TASKBAR_HEIGHT - 12;


            if (gui_point_in_rect(mx, my, tb_cx, tb_sy, start_w, tb_sh)) {
                if (gui_menu_active != MENU_NONE)
                    gui_mark_menu_region();
                gui_menu_active = (gui_menu_active == MENU_START) ? MENU_NONE : MENU_START;
                gui_menu_hover = -1;
                if (gui_menu_active != MENU_NONE)
                    gui_mark_menu_region();
                return;
            }

            int abx = tb_cx + start_w + 8;
            for (int i = 0; i < gui_window_count; i++) {
                int wid = gui_window_order[i];
                if (gui_windows[wid].id == -1) continue;
                if (gui_point_in_rect(mx, my, abx, tb_sy, btn_w, tb_sh)) {
                    gui_window_t *tw = &gui_windows[wid];
                    if (tw->anim_type != ANIM_NONE) { abx += btn_w + btn_gap; continue; }
                    if (wid == gui_focused_id && !(tw->flags & WIN_FLAG_MINIMIZED)) {

                        int tbx = abx + btn_w/2, tby = gui_screen_h - GUI_TASKBAR_HEIGHT/2;
                        gui_anim_start(wid, ANIM_MINIMIZE,
                                       tw->x, tw->y, tw->w, tw->h,
                                       tbx - 20, tby - 10, 40, 20);
                    } else {

                        int tbx = abx + btn_w/2, tby = gui_screen_h - GUI_TASKBAR_HEIGHT/2;
                        gui_anim_start(wid, ANIM_RESTORE,
                                       tbx - 20, tby - 10, 40, 20,
                                       tw->x, tw->y, tw->w, tw->h);
                        gui_focus_window(wid);
                    }
                    gui_needs_redraw = 1;
                    return;
                }
                abx += btn_w + btn_gap;
            }
            return;
        }


        int wid = gui_window_at(mx, my);
        if (wid >= 0) {
            gui_focus_window(wid);
            gui_window_t *w = &gui_windows[wid];

            if (gui_in_close_btn(w, mx, my)) {
                gui_destroy_window(wid);
                return;
            }
            if (gui_in_minimize_btn(w, mx, my)) {
                if (w->anim_type == ANIM_NONE) {

                    int tbx = gui_screen_w / 2, tby = gui_screen_h - GUI_TASKBAR_HEIGHT / 2;
                    gui_anim_start(wid, ANIM_MINIMIZE,
                                   w->x, w->y, w->w, w->h,
                                   tbx - 20, tby - 10, 40, 20);
                }
                gui_needs_redraw = 1;
                return;
            }
            if (gui_in_maximize_btn(w, mx, my)) {
                if (w->anim_type != ANIM_NONE) { gui_needs_redraw = 1; return; }
                if (w->flags & WIN_FLAG_MAXIMIZED) {

                    gui_anim_start(wid, ANIM_UNMAXIMIZE,
                                   w->x, w->y, w->w, w->h,
                                   w->saved_x, w->saved_y, w->saved_w, w->saved_h);
                } else {

                    w->saved_x = w->x; w->saved_y = w->y;
                    w->saved_w = w->w; w->saved_h = w->h;
                    gui_anim_start(wid, ANIM_MAXIMIZE,
                                   w->x, w->y, w->w, w->h,
                                   0, 0, gui_screen_w, gui_screen_h - GUI_TASKBAR_HEIGHT);
                }
                gui_needs_redraw = 1;
                return;
            }

            {
                int edge = gui_resize_edge(w, mx, my);
                if (edge != RESIZE_NONE) {
                    w->flags |= WIN_FLAG_RESIZING;
                    w->resize_edge = edge;
                    w->resize_ox = mx;
                    w->resize_oy = my;
                    w->resize_ow = w->w;
                    w->resize_oh = w->h;
                    w->resize_osx = w->x;
                    w->resize_osy = w->y;
                    resizing_win = wid;
                    return;
                }
            }
            if (gui_in_titlebar(w, mx, my)) {
                w->flags |= WIN_FLAG_DRAGGING;
                w->drag_ox = mx - w->x;
                w->drag_oy = my - w->y;
                dragging_win = wid;
                return;
            }
            if (w->on_mouse) {
                int cx = gui_win_content_x(wid);
                int cy = gui_win_content_y(wid);
                w->on_mouse(wid, ev->type, mx - cx, my - cy, ev->button);
            }
            return;
        }
    }


    if (ev->type == MOUSE_EVENT_PRESS && ev->button == MOUSE_BUTTON_LEFT) {
        if (gui_icons_mouse(ev->type, mx, my, ev->button)) {
            gui_needs_redraw = 1;
            return;
        }
    }


    if (ev->type == MOUSE_EVENT_DBLCLICK && ev->button == MOUSE_BUTTON_LEFT) {
        if (gui_window_at(mx, my) < 0 &&
            gui_icons_mouse(ev->type, mx, my, ev->button)) {
            gui_needs_redraw = 1;
            return;
        }
    }


    if (ev->type == MOUSE_EVENT_PRESS && ev->button == MOUSE_BUTTON_RIGHT) {
        if (gui_menu_active) {
            gui_mark_menu_region();
            gui_menu_active = MENU_NONE;
        } else {
            int wid = gui_window_at(mx, my);
            int icon = gui_icons_index_at(mx, my);
            gui_menu_target_win = -1;
            gui_menu_target_icon = -1;

            if (wid >= 0) {
                gui_menu_active = MENU_WINDOW;
                gui_menu_target_win = wid;
            } else if (icon >= 0) {
                gui_menu_active = MENU_ICON;
                gui_menu_target_icon = icon;
            } else if (my < gui_screen_h - GUI_TASKBAR_HEIGHT) {
                gui_menu_active = MENU_CONTEXT;
            }

            if (gui_menu_active != MENU_NONE) {
                gui_menu_x = mx;
                gui_menu_y = my;
                gui_menu_hover = -1;
                gui_mark_menu_region();
            }
        }
    }


    if (ev->type == MOUSE_EVENT_RELEASE && ev->button == MOUSE_BUTTON_LEFT) {

        gui_icons_mouse(ev->type, mx, my, ev->button);

        if (dragging_win >= 0) {
            gui_windows[dragging_win].flags &= ~WIN_FLAG_DRAGGING;
            dragging_win = -1;
            gui_needs_redraw = 1;
        } else if (resizing_win >= 0) {
            gui_window_t *rw = &gui_windows[resizing_win];
            rw->flags &= ~WIN_FLAG_RESIZING;
            if (rw->on_resize)
                rw->on_resize(resizing_win, rw->w, rw->h);
            resizing_win = -1;
            gui_needs_redraw = 1;
        } else if (gui_focused_id >= 0 && gui_windows[gui_focused_id].on_mouse) {
            gui_window_t *w = &gui_windows[gui_focused_id];
            int ccx = gui_win_content_x(gui_focused_id);
            int ccy = gui_win_content_y(gui_focused_id);
            w->on_mouse(gui_focused_id, ev->type, mx - ccx, my - ccy, ev->button);
        }
    }


    if (ev->type == MOUSE_EVENT_SCROLL) {
        if (gui_focused_id >= 0 && gui_windows[gui_focused_id].on_mouse) {
            gui_window_t *w = &gui_windows[gui_focused_id];
            w->on_mouse(gui_focused_id, ev->type, mx, my, ev->dy);
        }
    }


    if (ev->type == MOUSE_EVENT_DRAG || ev->type == MOUSE_EVENT_MOVE) {

        if (!gui_needs_redraw) gui_cursor_dirty = 1;

        if (ev->type == MOUSE_EVENT_DRAG) {
            gui_icons_mouse(ev->type, mx, my, ev->button);
        }

        if (resizing_win >= 0 && (ev->buttons & MOUSE_BUTTON_LEFT)) {
            gui_window_t *w = &gui_windows[resizing_win];
            int oldx = w->x, oldy = w->y, oldw = w->w, oldh = w->h;
            int dx = mx - w->resize_ox;
            int dy = my - w->resize_oy;
            int nw = w->resize_ow, nh = w->resize_oh;
            int nx = w->resize_osx, ny = w->resize_osy;
            int edge = w->resize_edge;

            if (edge == RESIZE_RIGHT || edge == RESIZE_TOP_RIGHT || edge == RESIZE_BOTTOM_RIGHT)
                nw = w->resize_ow + dx;
            if (edge == RESIZE_BOTTOM || edge == RESIZE_BOTTOM_LEFT || edge == RESIZE_BOTTOM_RIGHT)
                nh = w->resize_oh + dy;
            if (edge == RESIZE_LEFT || edge == RESIZE_TOP_LEFT || edge == RESIZE_BOTTOM_LEFT) {
                nw = w->resize_ow - dx;
                nx = w->resize_osx + dx;
            }
            if (edge == RESIZE_TOP || edge == RESIZE_TOP_LEFT || edge == RESIZE_TOP_RIGHT) {
                nh = w->resize_oh - dy;
                ny = w->resize_osy + dy;
            }


            if (nw < GUI_MIN_WIN_W) { nw = GUI_MIN_WIN_W; if (nx != w->resize_osx) nx = w->resize_osx + w->resize_ow - GUI_MIN_WIN_W; }
            if (nh < GUI_MIN_WIN_H) { nh = GUI_MIN_WIN_H; if (ny != w->resize_osy) ny = w->resize_osy + w->resize_oh - GUI_MIN_WIN_H; }

            w->x = nx; w->y = ny;
            w->w = nw; w->h = nh;
            gui_mark_region(oldx - 8, oldy - 8, oldw + 16, oldh + 16);
            gui_mark_region(w->x - 8, w->y - 8, w->w + 16, w->h + 16);
        }

        if (dragging_win >= 0 && (ev->buttons & MOUSE_BUTTON_LEFT)) {
            gui_window_t *w = &gui_windows[dragging_win];
            int oldx = w->x, oldy = w->y;
            w->x = mx - w->drag_ox;
            w->y = my - w->drag_oy;
            if (w->x < 0) w->x = 0;
            if (w->y < 0) w->y = 0;
            if (w->x + w->w > gui_screen_w) w->x = gui_screen_w - w->w;
            if (w->y + w->h > gui_screen_h - GUI_TASKBAR_HEIGHT)
                w->y = gui_screen_h - GUI_TASKBAR_HEIGHT - w->h;
            gui_mark_region(oldx - 8, oldy - 8, w->w + 16, w->h + 16);
            gui_mark_region(w->x - 8, w->y - 8, w->w + 16, w->h + 16);
        }


        if (ev->type == MOUSE_EVENT_DRAG && dragging_win < 0 && resizing_win < 0) {
            if (gui_focused_id >= 0 && gui_windows[gui_focused_id].on_mouse) {
                gui_window_t *w = &gui_windows[gui_focused_id];
                int ccx = gui_win_content_x(gui_focused_id);
                int ccy = gui_win_content_y(gui_focused_id);
                w->on_mouse(gui_focused_id, ev->type, mx - ccx, my - ccy, ev->button);
            }
        }


        if (gui_menu_active != MENU_NONE) {
            int item_count = 0;
            menu_item_t *items = active_menu_items(&item_count);
            int old_menu_hover = gui_menu_hover;
            gui_menu_hover = items ? gui_menu_hit_test(items, item_count, mx, my) : -1;
            if (gui_menu_hover != old_menu_hover) gui_mark_menu_region();
        }


        int old_hover = gui_hover_close_win;
        gui_hover_close_win = -1;
        for (int i = gui_window_count - 1; i >= 0; i--) {
            int wid = gui_window_order[i];
            gui_window_t *w = &gui_windows[wid];
            if (w->id == -1 || !(w->flags & WIN_FLAG_VISIBLE)) continue;
            if (gui_in_close_btn(w, mx, my)) {
                gui_hover_close_win = wid;
                break;
            }
        }
        if (gui_hover_close_win != old_hover) gui_needs_redraw = 1;


        {
            int new_cursor = CURSOR_ARROW;

            if (dragging_win >= 0) {
                new_cursor = CURSOR_MOVE;
            } else if (resizing_win >= 0) {
                int edge = gui_windows[resizing_win].resize_edge;
                if (edge == RESIZE_LEFT || edge == RESIZE_RIGHT)
                    new_cursor = CURSOR_RESIZE_H;
                else if (edge == RESIZE_TOP || edge == RESIZE_BOTTOM)
                    new_cursor = CURSOR_RESIZE_V;
                else
                    new_cursor = CURSOR_RESIZE_DIAG;
            } else {

                int wid = gui_window_at(mx, my);
                if (wid >= 0) {
                    gui_window_t *w = &gui_windows[wid];
                    int edge = gui_resize_edge(w, mx, my);
                    if (edge != 0 && (w->flags & WIN_FLAG_RESIZABLE) &&
                        !(w->flags & WIN_FLAG_MAXIMIZED)) {
                        if (edge == RESIZE_LEFT || edge == RESIZE_RIGHT)
                            new_cursor = CURSOR_RESIZE_H;
                        else if (edge == RESIZE_TOP || edge == RESIZE_BOTTOM)
                            new_cursor = CURSOR_RESIZE_V;
                        else
                            new_cursor = CURSOR_RESIZE_DIAG;
                    } else if (gui_in_close_btn(w, mx, my) ||
                               gui_in_minimize_btn(w, mx, my) ||
                               gui_in_maximize_btn(w, mx, my)) {
                        new_cursor = CURSOR_HAND;
                    } else if (gui_in_titlebar(w, mx, my)) {
                        new_cursor = CURSOR_ARROW;
                    } else {

                        new_cursor = CURSOR_ARROW;
                    }
                } else if (gui_menu_active != MENU_NONE) {
                    new_cursor = CURSOR_ARROW;
                } else {

                    int ty = gui_screen_h - GUI_TASKBAR_HEIGHT;
                    if (my >= ty) {
                        new_cursor = CURSOR_HAND;
                    } else {
                        new_cursor = CURSOR_ARROW;
                    }
                }
            }

            gui_cursor_set_state(new_cursor);
        }
    }
}


#define SC_TAB  0x0F
#define SC_F4   0x3E

void gui_handle_key(key_event_t *ev)
{
    int nofilter = 0;
    if (gui_focused_id >= 0 &&
        (gui_windows[gui_focused_id].flags & WIN_FLAG_NOFILTER))
        nofilter = 1;

    if (!ev->pressed && !nofilter) return;

    if (ev->pressed && ev->scancode == 0x37 &&
        (ev->extended || ev->ascii == 0)) {
        gui_take_screenshot();
        return;
    }

    if (desktop_dialog) {
        if (ev->ascii == 0x1B) {
            desktop_dialog = 0;
            gui_needs_redraw = 1;
            return;
        }
        if (ev->ascii == '\n') {
            int is_dir = (desktop_dialog == 1);
            if (desktop_create_named_item(is_dir, desktop_name) == 0)
                desktop_dialog = 0;
            gui_needs_redraw = 1;
            return;
        }
        if (ev->ascii == '\b') {
            if (desktop_name_len > 0)
                desktop_name[--desktop_name_len] = '\0';
            gui_needs_redraw = 1;
            return;
        }
        if (ev->ascii >= 32 && ev->ascii < 127 &&
            desktop_name_len < (int)sizeof(desktop_name) - 1) {
            desktop_name[desktop_name_len++] = (char)ev->ascii;
            desktop_name[desktop_name_len] = '\0';
            gui_needs_redraw = 1;
            return;
        }
        return;
    }

    if ((ev->modifiers & KEY_MOD_ALT) && ev->scancode == SC_TAB && !ev->extended && !nofilter) {

        int visible[GUI_MAX_WINDOWS];
        int vcount = 0;
        for (int i = 0; i < gui_window_count; i++) {
            int wid = gui_window_order[i];
            if (gui_windows[wid].id != -1 && !(gui_windows[wid].flags & WIN_FLAG_MINIMIZED))
                visible[vcount++] = wid;
        }
        if (vcount <= 1) return;

        int cur = -1;
        for (int i = 0; i < vcount; i++) {
            if (visible[i] == gui_focused_id) { cur = i; break; }
        }

        int next = (cur + 1) % vcount;
        gui_focus_window(visible[next]);
        gui_needs_redraw = 1;
        return;
    }


    if ((ev->modifiers & KEY_MOD_ALT) && ev->scancode == SC_F4 && !ev->extended) {
        if (gui_focused_id >= 0 && (gui_windows[gui_focused_id].flags & WIN_FLAG_CLOSABLE)) {
            gui_destroy_window(gui_focused_id);
            gui_needs_redraw = 1;
        }
        return;
    }


    if (!ev->ascii && !ev->extended && !nofilter) return;


    if (ev->ascii == 27 && gui_menu_active) {
        gui_mark_menu_region();
        gui_menu_active = MENU_NONE;
        return;
    }


    if (gui_focused_id >= 0 && gui_windows[gui_focused_id].on_key) {
        gui_windows[gui_focused_id].on_key(gui_focused_id, ev);
    }
}



static void gui_pump_events(void)
{
    key_event_t kev;
    while (keyboard_get_event(&kev)) {
        gui_handle_key(&kev);
    }

    mouse_event_t mev;
    while (mouse_get_event(&mev)) {
        gui_handle_mouse(&mev);
    }

    if (gui_needs_redraw) {
        gui_redraw_all();
        fb_swap_buffers();
    }
}

int gui_composer_tick(void)
{
    /* Run at most once per PIT tick no matter how many callers (syscalls,
     * kernel loop, scheduler slice). Keeps clock/animation cadence fixed. */
    static uint64_t last_compose_pit = 0;
    static int last_status = 0;
    if (pit_get_ticks() == last_compose_pit) return last_status;
    last_compose_pit = pit_get_ticks();

    if (gui_win_any_updating()) return last_status;

    int user_win = gui_user_dirty_win;
    int taskbar_dirty = gui_taskbar_dirty;
    gui_user_dirty_win = -1;
    gui_taskbar_dirty = 0;
    int had_events = 0;

    key_event_t kev;
    while (keyboard_get_event(&kev)) {
        gui_handle_key(&kev);
        had_events = 1;
    }

    mouse_event_t mev;
    while (mouse_get_event(&mev)) {
        gui_handle_mouse(&mev);
        had_events = 1;
    }

    net_poll();
    wav_tick();
    gui_notify_tick();
    gui_anim_tick();

    int region_active = region_dirty;
    int rx = region_x, ry = region_y, rw = region_w, rh = region_h;
    region_dirty = 0;
    if (region_active &&
        (long)rw * rh > (long)gui_screen_w * gui_screen_h * 3 / 4) {
        gui_needs_redraw = 1;
        region_active = 0;
    }

    static int compose_clock = 0;
    compose_clock++;
    if (compose_clock >= 100) {
        compose_clock = 0;
        gui_taskbar_dirty = 1;   /* clock / uptime pill, not the whole DE */
        gui_sysmon_tick();       /* keep CPU bars live while sysmon is on top */
    }

    int has_anim = 0;
    for (int i = 0; i < GUI_MAX_WINDOWS; i++) {
        if (gui_windows[i].id != -1 && gui_windows[i].anim_type != ANIM_NONE) {
            has_anim = 1;
            break;
        }
    }

    int result = 0;
    if (gui_needs_redraw) result |= 1;
    if (gui_running)      result |= 2;
    if (had_events || has_anim || user_win >= 0 || taskbar_dirty || region_active)
        result |= 4;
    if (gui_cursor_dirty && !gui_needs_redraw) result |= 8;

    if (gui_needs_redraw) {
        gui_redraw_all();
        fb_swap_buffers();
        mouse_state_t *ms = mouse_get_state();
        framebuffer_t *fb = fb_get_info();
        if (fb && fb->addr)
            gui_cursor_draw(fb->addr, fb->pitch, ms->x, ms->y,
                            (int)fb->width, (int)fb->height);
    } else if (region_active) {
        gui_redraw_region(rx, ry, rw, rh);
        if (user_win >= 0) gui_user_dirty_win = user_win;
        if (taskbar_dirty) gui_taskbar_dirty = 1;
    } else if (user_win >= 0) {
        if (!gui_redraw_window_region(user_win)) {
            gui_redraw_all();
            fb_swap_buffers();
            mouse_state_t *ms = mouse_get_state();
            framebuffer_t *fb = fb_get_info();
            if (fb && fb->addr)
                gui_cursor_draw(fb->addr, fb->pitch, ms->x, ms->y,
                                (int)fb->width, (int)fb->height);
        }
    } else if (taskbar_dirty && !has_anim) {
        int ox, oy, ow, oh;
        fb_get_clip(&ox, &oy, &ow, &oh);
        fb_set_clip(0, gui_screen_h - GUI_TASKBAR_HEIGHT,
                    gui_screen_w, GUI_TASKBAR_HEIGHT);
        gui_draw_taskbar();
        fb_set_clip(ox, oy, ow, oh);
        gui_restore_old_cursor();
        fb_copy_rect(0, gui_screen_h - GUI_TASKBAR_HEIGHT,
                     gui_screen_w, GUI_TASKBAR_HEIGHT);
        framebuffer_t *fb = fb_get_info();
        if (fb && fb->addr) {
            mouse_state_t *ms = mouse_get_state();
            const cursor_def_t *cur = gui_cursor_get_current();
            gui_cursor_draw(fb->addr, fb->pitch, ms->x, ms->y,
                            (int)fb->width, (int)fb->height);
            prev_cx = ms->x;
            prev_cy = ms->y;
            prev_hot_x = cur->hot_x;
            prev_hot_y = cur->hot_y;
        }
        gui_cursor_dirty = 0;
    } else if (gui_cursor_dirty) {
        gui_redraw_cursor_only();
    }

    last_status = result;
    return result;
}

void gui_run(void)
{
    gui_running = 1;


    keyboard_set_callback(NULL);
    mouse_set_event_callback(NULL);
    mouse_hide_cursor();
    fb_set_vram_hooks(NULL, NULL);
    fb_console_clear();


    wav_set_gui_pump(gui_pump_events);

    serial_puts("[GUI] Entering ZurichDE\n");

    gui_icons_init();

    /* Restore the saved wallpaper preference (generated aurora by default,
     * or the BMP on disk when the user chose "Photo" in Settings). */
    gui_settings_apply();

    gui_notify("Welcome", "ZurichDE is ready");

    gui_redraw_all();
    fb_swap_buffers();

    {
        framebuffer_t *fb = fb_get_info();
        if (fb && fb->addr) {
            mouse_state_t *ms = mouse_get_state();
            gui_cursor_draw(fb->addr, fb->pitch, ms->x, ms->y,
                            (int)fb->width, (int)fb->height);
        }
    }

    while (gui_running) {
        gui_composer_tick();

        extern volatile int cpu_in_idle;
        cpu_in_idle = 1;
        __asm__ volatile("sti; hlt");
        cpu_in_idle = 0;
    }


    serial_puts("[GUI] Exiting ZurichDE\n");


    gui_destroy_all_windows();


    wav_set_gui_pump(NULL);


    extern void shell_reset_cwd(void);
    shell_reset_cwd();


    extern void shell_input(char c);
    extern void shell_mouse_handler(mouse_event_t *event);
    keyboard_set_callback(shell_input);
    mouse_set_event_callback(shell_mouse_handler);


    mouse_restore_vram_hooks();
    mouse_show_cursor();

    fb_console_clear();
    fb_swap_buffers();
}
