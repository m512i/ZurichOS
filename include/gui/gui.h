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
#define WIN_FLAG_NOFILTER   (1 << 8)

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

#define GUI_BAR          FB_RGB(14, 15, 19)   /* taskbar / panels       */
#define GUI_SURFACE      FB_RGB(21, 22, 27)   /* windows / menus        */
#define GUI_SURFACE_ALT  FB_RGB(28, 30, 36)   /* inset / idle pills     */
#define GUI_SURFACE_LIFT FB_RGB(38, 40, 48)   /* hover / active pills   */
#define GUI_EDGE         FB_RGB(56, 58, 66)   /* hairlines / borders    */
#define GUI_TEXT         FB_RGB(214, 217, 224)
#define GUI_TEXT_DIM     FB_RGB(140, 144, 155)
#define GUI_TEXT_FAINT   FB_RGB(96, 100, 108)
#define GUI_ACCENT       FB_RGB(86, 156, 214)
#define GUI_ACCENT_HI    FB_RGB(113, 181, 235)
#define GUI_ACCENT_PILL  FB_RGB(38, 55, 72)   /* accent-tinted pill bg  */
#define GUI_DANGER       FB_RGB(196, 43, 28)
#define GUI_DANGER_HI    FB_RGB(220, 60, 45)
#define GUI_PANEL_RADIUS 8
#define GUI_PILL_RADIUS  6

#define GUI_COLOR_DESKTOP       GUI_BAR
#define GUI_COLOR_TASKBAR       GUI_BAR
#define GUI_COLOR_TASKBAR_TEXT  GUI_TEXT
#define GUI_COLOR_TITLEBAR      GUI_SURFACE
#define GUI_COLOR_TITLEBAR_ACTIVE GUI_SURFACE_LIFT
#define GUI_COLOR_TITLE_TEXT    GUI_TEXT
#define GUI_COLOR_WINDOW_BG     GUI_SURFACE
#define GUI_COLOR_WINDOW_BORDER GUI_EDGE
#define GUI_COLOR_CLOSE_BTN     GUI_SURFACE_LIFT
#define GUI_COLOR_CLOSE_HOVER   GUI_DANGER
#define GUI_COLOR_CLOCK_TEXT    GUI_TEXT
#define GUI_COLOR_BTN_BG        GUI_SURFACE_ALT
#define GUI_COLOR_BTN_HOVER     GUI_SURFACE_LIFT

void gui_fill_round(int x, int y, int w, int h, int r, uint32_t color);
void gui_fill_round_a(int x, int y, int w, int h, int r, uint32_t rgb, unsigned int a);
void gui_draw_round_outline(int x, int y, int w, int h, int r, uint32_t color);
void gui_soft_shadow(int x, int y, int w, int h, int r);
void gui_draw_text_center(int x, int y, int w, int h, const char *s, int px,
                          uint32_t fg, uint32_t bg);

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

int gui_composer_tick(void);

/* Window management */
int gui_create_window(const char *title, int x, int y, int w, int h, uint32_t flags);
void gui_destroy_window(int id);
void gui_destroy_window_immediate(int id);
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
int  gui_icons_index_at(int mx, int my);
int  gui_icons_action_at(int mx, int my);
int  gui_icons_action_index(int idx);
int  gui_icons_add_file(const char *path, const char *label, int is_dir);
const char *gui_icons_path_index(int idx);
int  gui_icons_is_dir_index(int idx);
void gui_icons_snap_index(int idx);
void gui_icons_snap_all(void);
void gui_icons_save_positions(void);

/* File Manager */
int gui_filemanager_create(void);
int gui_filemanager_create_at(const char *path);

/* Text Editor */
int gui_editor_create(const char *path);

/* Wallpaper */
int gui_wallpaper_load(const char *path);
void gui_wallpaper_draw(void);
int gui_wallpaper_loaded(void);
void gui_wallpaper_generate(void);

int gui_browser_create(void);

#endif
