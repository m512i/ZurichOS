/* ZurichOS GUI - Window Manager and Desktop
 * Framebuffer-based windowing system
 */

#ifndef _GUI_GUI_H
#define _GUI_GUI_H

#include <stdint.h>
#include <drivers/keyboard.h>

/* Screen dimensions (set at runtime) */
#define GUI_TASKBAR_HEIGHT  40
#define GUI_TITLEBAR_HEIGHT 34
#define GUI_BORDER_WIDTH    1
#define GUI_CLOSE_BTN_SIZE  20
#define GUI_MAX_WINDOWS     16
#define GUI_MAX_TITLE       64

/* Window flags */
#define WIN_FLAG_VISIBLE    (1 << 0)
#define WIN_FLAG_FOCUSED    (1 << 1)
#define WIN_FLAG_DRAGGING   (1 << 2)
#define WIN_FLAG_RESIZABLE  (1 << 3)
#define WIN_FLAG_CLOSABLE   (1 << 4)
#define WIN_FLAG_MINIMIZED  (1 << 5)
#define WIN_FLAG_MAXIMIZED  (1 << 6)
#define WIN_FLAG_RESIZING   (1 << 7)

/* Animation types */
#define ANIM_NONE       0
#define ANIM_OPEN       1
#define ANIM_CLOSE      2
#define ANIM_MINIMIZE   3
#define ANIM_RESTORE    4
#define ANIM_MAXIMIZE   5
#define ANIM_UNMAXIMIZE 6

/* Animation tuning */
#define ANIM_DURATION   6   /* ticks (frames) per animation */

/* Resize edge identifiers */
#define RESIZE_NONE         0
#define RESIZE_LEFT         1
#define RESIZE_RIGHT        2
#define RESIZE_TOP          3
#define RESIZE_BOTTOM       4
#define RESIZE_TOP_LEFT     5
#define RESIZE_TOP_RIGHT    6
#define RESIZE_BOTTOM_LEFT  7
#define RESIZE_BOTTOM_RIGHT 8

/* Resize grab zone width (pixels) */
#define GUI_RESIZE_BORDER   5

/* Minimum window dimensions */
#define GUI_MIN_WIN_W       120
#define GUI_MIN_WIN_H       80

/* GUI color scheme - Windows 11 inspired dark theme */
#define GUI_COLOR_DESKTOP       FB_RGB(16, 16, 16)
#define GUI_COLOR_TASKBAR       FB_RGB(32, 32, 32)
#define GUI_COLOR_TASKBAR_TEXT  FB_RGB(200, 200, 200)
#define GUI_COLOR_TITLEBAR      FB_RGB(32, 32, 32)
#define GUI_COLOR_TITLEBAR_ACTIVE FB_RGB(40, 40, 40)
#define GUI_COLOR_TITLE_TEXT    FB_RGB(230, 230, 230)
#define GUI_COLOR_WINDOW_BG     FB_RGB(32, 32, 32)
#define GUI_COLOR_WINDOW_BORDER FB_RGB(58, 58, 58)
#define GUI_COLOR_CLOSE_BTN     FB_RGB(50, 50, 50)
#define GUI_COLOR_CLOSE_HOVER   FB_RGB(196, 43, 28)
#define GUI_COLOR_CLOCK_TEXT    FB_RGB(255, 255, 255)
#define GUI_COLOR_BTN_BG        FB_RGB(45, 45, 45)
#define GUI_COLOR_BTN_HOVER     FB_RGB(55, 55, 55)

/* Window paint callback: called when window content area needs redraw */
typedef void (*gui_paint_fn)(int win_id, int cx, int cy, int cw, int ch);
/* Window keyboard callback (receives full key event for arrow keys, modifiers, etc.) */
typedef void (*gui_key_fn)(int win_id, key_event_t *ev);
/* Window mouse callback */
typedef void (*gui_mouse_fn)(int win_id, int type, int x, int y, int btn);
/* Window destroy callback — called before userdata is freed */
typedef void (*gui_destroy_fn)(int win_id);

typedef struct {
    int id;
    int x, y, w, h;            /* Outer bounds including titlebar+border */
    char title[GUI_MAX_TITLE];
    uint32_t flags;

    /* Callbacks */
    gui_paint_fn   on_paint;
    gui_key_fn     on_key;
    gui_mouse_fn   on_mouse;
    gui_destroy_fn on_destroy;

    /* Drag state */
    int drag_ox, drag_oy;

    /* Resize state */
    int resize_edge;      /* which edge/corner is being dragged */
    int resize_ox, resize_oy;  /* mouse offset at resize start */
    int resize_ow, resize_oh;  /* original size at resize start */
    int resize_osx, resize_osy; /* original position at resize start */

    /* Resize callback — notified when window size changes */
    void (*on_resize)(int win_id, int new_w, int new_h);

    /* Saved geometry for maximize/restore */
    int saved_x, saved_y, saved_w, saved_h;

    /* User data pointer */
    void *userdata;

    /* Animation state */
    int anim_type;        /* ANIM_NONE / ANIM_OPEN / ... */
    int anim_tick;        /* 0..ANIM_DURATION */
    /* Lerp geometry: animate from (ax0,ay0,aw0,ah0) to (ax1,ay1,aw1,ah1) */
    int ax0, ay0, aw0, ah0;
    int ax1, ay1, aw1, ah1;
} gui_window_t;

/* Helper: start a window animation */
void gui_anim_start(int win_id, int type,
                    int x0, int y0, int w0, int h0,
                    int x1, int y1, int w1, int h1);

/* Animation tick — advance all window animations */
void gui_anim_tick(void);

/* Initialize the GUI system */
void gui_init(void);

/* Enter the GUI event loop (replaces shell_run) */
void gui_run(void);

/* Window management */
int gui_create_window(const char *title, int x, int y, int w, int h, uint32_t flags);
void gui_destroy_window(int id);
void gui_destroy_all_windows(void);
gui_window_t *gui_get_window(int id);
void gui_set_paint_callback(int id, gui_paint_fn fn);
void gui_set_key_callback(int id, gui_key_fn fn);
void gui_set_mouse_callback(int id, gui_mouse_fn fn);
void gui_focus_window(int id);
void gui_set_title(int id, const char *title);

/* Drawing helpers (draw into a window's content area) */
void gui_win_fill_rect(int win_id, int x, int y, int w, int h, uint32_t color);
void gui_win_draw_text(int win_id, int x, int y, const char *str, uint32_t fg, uint32_t bg);
void gui_win_draw_char(int win_id, int x, int y, char c, uint32_t fg, uint32_t bg);

/* Get window content area dimensions */
int gui_win_content_x(int win_id);
int gui_win_content_y(int win_id);
int gui_win_content_w(int win_id);
int gui_win_content_h(int win_id);

/* Request a redraw */
void gui_invalidate(int win_id);
void gui_redraw_all(void);

/* Terminal emulator */
int gui_terminal_create(int x, int y, int w, int h);

/* System monitor */
int gui_sysmon_create(void);

/* Notification system */
void gui_notify(const char *title, const char *message);
void gui_notify_tick(void);
void gui_notify_draw(void);
int gui_notify_click(int mx, int my);

/* Desktop icons */
void gui_icons_init(void);
void gui_icons_draw(void);
int gui_icons_mouse(int type, int mx, int my, int btn);
void gui_icon_activate(int action);

/* File Manager */
int gui_filemanager_create(void);

/* Text Editor */
int gui_editor_create(const char *path);

/* Wallpaper */
int gui_wallpaper_load(const char *path);
void gui_wallpaper_draw(void);
int gui_wallpaper_loaded(void);
void gui_wallpaper_generate(void);

#endif
