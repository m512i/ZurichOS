/* ZurichOS GUI - Notification System
 * Toast-style popups that appear at the top-right and auto-dismiss
 */

#include <gui/gui_internal.h>
#include <drivers/pit.h>

#define NOTIFY_MAX       4
#define NOTIFY_WIDTH     260
#define NOTIFY_HEIGHT    48
#define NOTIFY_PAD       8
#define NOTIFY_DURATION  4000
#define NOTIFY_CLOSE_SIZE 14

typedef struct {
    int active;
    char title[32];
    char message[64];
    uint64_t expire_time;
} notification_t;

static notification_t notifications[NOTIFY_MAX];

void gui_notify(const char *title, const char *message)
{
    
    int slot = -1;
    uint64_t oldest = 0xFFFFFFFFFFFFFFFFULL;
    int oldest_slot = 0;

    for (int i = 0; i < NOTIFY_MAX; i++) {
        if (!notifications[i].active) {
            slot = i;
            break;
        }
        if (notifications[i].expire_time < oldest) {
            oldest = notifications[i].expire_time;
            oldest_slot = i;
        }
    }
    if (slot < 0) slot = oldest_slot;

    notification_t *n = &notifications[slot];
    n->active = 1;
    strncpy(n->title, title, 31);
    n->title[31] = '\0';
    strncpy(n->message, message, 63);
    n->message[63] = '\0';
    n->expire_time = pit_get_uptime_ms() + NOTIFY_DURATION;

    gui_needs_redraw = 1;
}

void gui_notify_tick(void)
{
    uint64_t now = pit_get_uptime_ms();
    for (int i = 0; i < NOTIFY_MAX; i++) {
        if (notifications[i].active && now >= notifications[i].expire_time) {
            notifications[i].active = 0;
            gui_needs_redraw = 1;
        }
    }
}

int gui_notify_has_active(void)
{
    for (int i = 0; i < NOTIFY_MAX; i++)
        if (notifications[i].active) return 1;
    return 0;
}

void gui_notify_draw(void)
{
    int x = gui_screen_w - NOTIFY_WIDTH - 10;
    int y = 10;

    for (int i = 0; i < NOTIFY_MAX; i++) {
        if (!notifications[i].active) continue;

        gui_soft_shadow(x, y, NOTIFY_WIDTH, NOTIFY_HEIGHT, GUI_PANEL_RADIUS);

        gui_fill_round(x, y, NOTIFY_WIDTH, NOTIFY_HEIGHT, GUI_PANEL_RADIUS, GUI_SURFACE);
        gui_draw_round_outline(x, y, NOTIFY_WIDTH, NOTIFY_HEIGHT, GUI_PANEL_RADIUS, GUI_EDGE);
        gui_fill_round(x + 4, y + 9, 3, NOTIFY_HEIGHT - 18, 1, GUI_ACCENT);

        int cbx = x + NOTIFY_WIDTH - NOTIFY_CLOSE_SIZE - 4;
        int cby = y + 4;
        gui_draw_text_center(cbx, cby, NOTIFY_CLOSE_SIZE, NOTIFY_CLOSE_SIZE,
                             "x", 12, GUI_TEXT_FAINT, GUI_SURFACE);

        fb_draw_string(x + NOTIFY_PAD + 6, y + 10,
                       notifications[i].title, GUI_TEXT, GUI_SURFACE);
        fb_draw_string(x + NOTIFY_PAD + 6, y + 28,
                       notifications[i].message, GUI_TEXT_DIM, GUI_SURFACE);

        y += NOTIFY_HEIGHT + 6;
    }
}

int gui_notify_click(int mx, int my)
{
    int x = gui_screen_w - NOTIFY_WIDTH - 10;
    int y = 10;

    for (int i = 0; i < NOTIFY_MAX; i++) {
        if (!notifications[i].active) continue;

        
        int cbx = x + NOTIFY_WIDTH - NOTIFY_CLOSE_SIZE - 4;
        int cby = y + 4;
        if (mx >= cbx && mx < cbx + NOTIFY_CLOSE_SIZE &&
            my >= cby && my < cby + NOTIFY_CLOSE_SIZE) {
            notifications[i].active = 0;
            gui_needs_redraw = 1;
            return 1; 
        }

        y += NOTIFY_HEIGHT + 6;
    }
    return 0;
}
