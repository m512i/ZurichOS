/* ZurichOS GUI - Desktop Icons
 * Movable icons on the desktop that launch applications
 */

#include <gui/gui.h>
#include <gui/gui_internal.h>
#include <drivers/framebuffer.h>
#include <string.h>

#define ICON_SIZE       56
#define ICON_LABEL_H    16
#define ICON_TOTAL_H    (ICON_SIZE + ICON_LABEL_H + 6)
#define ICON_SPACING_Y  (ICON_TOTAL_H + 16)
#define MAX_ICONS       8

#define ICON_BG         FB_RGB(26, 26, 26)
#define ICON_BORDER     FB_RGB(44, 44, 44)
#define ICON_SEL_BG     FB_RGB(38, 38, 38)
#define ICON_SEL_BORDER FB_RGB(100, 100, 100)
#define ICON_LABEL_FG   FB_RGB(190, 190, 190)
#define ICON_LABEL_BG   GUI_COLOR_DESKTOP

typedef struct {
    int x, y;
    const char *label;
    int action;
    int active;
    
    uint32_t glyph_color;
    char glyph_char;   
} desktop_icon_t;

static desktop_icon_t icons[MAX_ICONS];
static int icon_count = 0;
static int dragging_icon = -1;
static int drag_ox, drag_oy;
static int selected_icon = -1;
static int icon_was_dragged = 0;

static void add_icon(int x, int y, const char *label, int action,
                     uint32_t color, char glyph)
{
    if (icon_count >= MAX_ICONS) return;
    desktop_icon_t *ic = &icons[icon_count++];
    ic->x = x;
    ic->y = y;
    ic->label = label;
    ic->action = action;
    ic->active = 1;
    ic->glyph_color = color;
    ic->glyph_char = glyph;
}

void gui_icons_init(void)
{
    icon_count = 0;
    int x = 20;
    int y = 20;

    add_icon(x, y, "Terminal", ACT_TERMINAL,
             FB_RGB(220, 220, 220), '>');
    y += ICON_SPACING_Y;

    add_icon(x, y, "Files", ACT_FILEMANAGER,
             FB_RGB(200, 200, 200), 'F');
    y += ICON_SPACING_Y;

    add_icon(x, y, "System Mon", ACT_SYSMON,
             FB_RGB(180, 180, 180), 'S');
    y += ICON_SPACING_Y;

    add_icon(x, y, "About", ACT_ABOUT,
             FB_RGB(160, 160, 160), '?');
}

static void draw_icon_glyph(int x, int y, int w, int h,
                             uint32_t color, char ch)
{
    /* Inner area with subtle inset */
    int ix = x + 10, iy = y + 8;
    int iw = w - 20, ih = h - 16;
    fb_fill_rect(ix, iy, iw, ih, FB_RGB(20, 20, 20));
    fb_draw_rect(ix, iy, iw, ih, FB_RGB(50, 50, 50));

    /* Centered glyph character */
    int cx = x + (w - 8) / 2;
    int cy = y + (h - 16) / 2;
    fb_draw_char(cx, cy, ch, color, FB_RGB(20, 20, 20));
}

void gui_icons_draw(void)
{
    for (int i = 0; i < icon_count; i++) {
        if (!icons[i].active) continue;
        desktop_icon_t *ic = &icons[i];

        int sel = (i == selected_icon);
        uint32_t bg = sel ? ICON_SEL_BG : ICON_BG;
        uint32_t border = sel ? ICON_SEL_BORDER : ICON_BORDER;

        /* Icon background with subtle border */
        fb_fill_rect(ic->x, ic->y, ICON_SIZE, ICON_SIZE, bg);
        fb_draw_rect(ic->x, ic->y, ICON_SIZE, ICON_SIZE, border);

        /* Selection indicator - bottom accent line */
        if (sel) {
            fb_draw_hline(ic->x + 4, ic->y + ICON_SIZE - 2, ICON_SIZE - 8, FB_RGB(255, 255, 255));
        }

        /* Glyph */
        draw_icon_glyph(ic->x, ic->y, ICON_SIZE, ICON_SIZE,
                        ic->glyph_color, ic->glyph_char);

        /* Centered label below icon */
        int label_len = strlen(ic->label);
        int label_px = label_len * 8;
        int lx = ic->x + (ICON_SIZE - label_px) / 2;
        int ly = ic->y + ICON_SIZE + 4;
        fb_draw_string(lx, ly, ic->label, ICON_LABEL_FG, ICON_LABEL_BG);
    }
}

static int icon_hit_test(int mx, int my)
{
    for (int i = icon_count - 1; i >= 0; i--) {
        if (!icons[i].active) continue;
        if (mx >= icons[i].x && mx < icons[i].x + ICON_SIZE &&
            my >= icons[i].y && my < icons[i].y + ICON_TOTAL_H) {
            return i;
        }
    }
    return -1;
}

int gui_icons_mouse(int type, int mx, int my, int btn)
{
    if (type == MOUSE_EVENT_PRESS && btn == MOUSE_BUTTON_LEFT) {
        int hit = icon_hit_test(mx, my);
        if (hit >= 0) {
            if (hit == selected_icon && !icon_was_dragged) {
                
                selected_icon = -1;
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
        
        if (icons[dragging_icon].x < 0) icons[dragging_icon].x = 0;
        if (icons[dragging_icon].y < 0) icons[dragging_icon].y = 0;
        if (icons[dragging_icon].x + ICON_SIZE > gui_screen_w)
            icons[dragging_icon].x = gui_screen_w - ICON_SIZE;
        if (icons[dragging_icon].y + ICON_TOTAL_H > gui_screen_h - GUI_TASKBAR_HEIGHT)
            icons[dragging_icon].y = gui_screen_h - GUI_TASKBAR_HEIGHT - ICON_TOTAL_H;
        gui_needs_redraw = 1;
        return 1;
    }

    if (type == MOUSE_EVENT_RELEASE && btn == MOUSE_BUTTON_LEFT) {
        if (dragging_icon >= 0) {
            dragging_icon = -1;
            gui_needs_redraw = 1;
            return 1;
        }
    }

    return 0;
}
