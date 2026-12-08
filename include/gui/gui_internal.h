/* ZurichOS GUI - Internal shared state header
 * Used by gui_wm.c, gui_draw.c, gui_desktop.c
 */

#ifndef _GUI_INTERNAL_H
#define _GUI_INTERNAL_H

#include <gui/gui.h>
#include <drivers/framebuffer.h>
#include <drivers/mouse.h>
#include <drivers/keyboard.h>
#include <drivers/serial.h>
#include <drivers/rtc.h>
#include <mm/heap.h>
#include <string.h>


extern gui_window_t gui_windows[GUI_MAX_WINDOWS];
extern int gui_window_order[GUI_MAX_WINDOWS];
extern int gui_window_count;
extern int gui_focused_id;
extern int gui_screen_w, gui_screen_h;
extern int gui_running;
extern int gui_needs_redraw;
extern int gui_cursor_dirty;
extern int gui_hover_close_win;
extern int gui_user_dirty_win;
extern int gui_taskbar_dirty;


#define MENU_NONE       0
#define MENU_START      1
#define MENU_CONTEXT    2
#define MENU_WINDOW     3
#define MENU_ICON       4

extern int gui_menu_active;
extern int gui_menu_x, gui_menu_y;
extern int gui_menu_hover;
extern int gui_menu_target_win;
extern int gui_menu_target_icon;


#define WIN_BTN_SIZE 14
#define WIN_BTN_PAD  8

#define GUI_TASKBAR_START_W 44
#define GUI_TASKBAR_BTN_W   92
#define GUI_TASKBAR_BTN_GAP 4

#define GUI_MENU_W 236


typedef struct {
    const char *label;
    int action;
    int disabled;
    int separator;
} menu_item_t;

#define ACT_TERMINAL     1
#define ACT_ABOUT        2
#define ACT_LOGOUT       3
#define ACT_SYSMON       4
#define ACT_FILEMANAGER  5
#define ACT_EDITOR       6
#define ACT_BROWSER      7
#define ACT_DOOM         8
#define ACT_SETTINGS     9
#define ACT_NEW_FOLDER   10
#define ACT_NEW_FILE     11
#define ACT_WALLPAPER    12
#define ACT_MINIMIZE_WIN 13
#define ACT_MAXIMIZE_WIN 14
#define ACT_CLOSE_WIN    15
#define ACT_RESTORE_WIN  16
#define ACT_ICON_OPEN    17
#define ACT_ICON_SNAP    18
#define ACT_ICON_PROPS   19
#define ACT_OPEN_PATH    20
#define ACT_YOUTUBE      21
#define ACT_MUSIC        22


void gui_draw_desktop(void);
void gui_draw_taskbar(void);
void gui_draw_window(gui_window_t *w);
void gui_draw_menu(menu_item_t *items, int count, int mx, int my);

const uint32_t *gui_icon_art(int action);
void gui_draw_icon_art(const uint32_t *art, int x, int y, int size);
int  gui_menu_height(menu_item_t *items, int count);
int  gui_menu_hit_test(menu_item_t *items, int count, int mx, int my);
void gui_draw_cursor(int cx, int cy);


int gui_point_in_rect(int px, int py, int rx, int ry, int rw, int rh);
int gui_window_at(int x, int y);
int gui_in_titlebar(gui_window_t *w, int x, int y);
int gui_in_close_btn(gui_window_t *w, int x, int y);
int gui_in_minimize_btn(gui_window_t *w, int x, int y);
int gui_in_maximize_btn(gui_window_t *w, int x, int y);
int gui_resize_edge(gui_window_t *w, int x, int y);


void gui_handle_mouse(mouse_event_t *ev);
void gui_handle_key(key_event_t *ev);


void gui_about_paint(int win_id, int cx, int cy, int cw, int ch);
void gui_redraw_cursor_only(void);

typedef struct {
    unsigned int type;  /* 1 = key, 2 = mouse */
    int a, b, c, d;
} gui_app_event_t;

int gui_win_create(uint32_t pid, const char *title, int x, int y, int sw, int sh);
int gui_win_blit(uint32_t pid, int win, const uint8_t *src, int sw, int sh);
int gui_win_fill(uint32_t pid, int win, int x, int y, int w, int h, uint32_t color);
int gui_win_text(uint32_t pid, int win, int x, int y, const char *str,
                 uint32_t fg, uint32_t bg);
int gui_win_begin(uint32_t pid, int win);
int gui_win_end(uint32_t pid, int win);
int gui_win_any_updating(void);
void gui_win_reset_all(void);
int gui_win_get_event(uint32_t pid, int win, gui_app_event_t *out);
int gui_notify_has_active(void);
int gui_redraw_window_region(int win_id);
void gui_desktop_reset_ui(void);
void gui_sysmon_tick(void);
void gui_take_screenshot(void);
void gui_win_destroy(uint32_t pid, int win);
int gui_win_set_title(uint32_t pid, int win, const char *title);
int gui_win_focus(uint32_t pid, int win);
void gui_win_cleanup_pid(uint32_t pid);

#endif
