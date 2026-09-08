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


#define MENU_NONE       0
#define MENU_START      1
#define MENU_CONTEXT    2

extern int gui_menu_active;
extern int gui_menu_x, gui_menu_y;
extern int gui_menu_hover;


#define WIN_BTN_SIZE 14
#define WIN_BTN_PAD  8


typedef struct {
    const char *label;
    int action;
} menu_item_t;

#define ACT_TERMINAL    1
#define ACT_ABOUT       2
#define ACT_LOGOUT      3
#define ACT_SYSMON      4
#define ACT_FILEMANAGER 5
#define ACT_EDITOR      6
#define ACT_BROWSER     7
#define ACT_DOOM        8


void gui_draw_desktop(void);
void gui_draw_taskbar(void);
void gui_draw_window(gui_window_t *w);
void gui_draw_menu(menu_item_t *items, int count, int mx, int my);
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
int gui_win_get_event(uint32_t pid, int win, gui_app_event_t *out);
void gui_win_destroy(uint32_t pid, int win);
int gui_win_set_title(uint32_t pid, int win, const char *title);
int gui_win_focus(uint32_t pid, int win);
void gui_win_cleanup_pid(uint32_t pid);

#endif
