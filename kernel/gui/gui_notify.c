/* ZurichOS GUI - Notification System
 * Toast-style popups that appear at the top-right and auto-dismiss
 */

#include <gui/gui_internal.h>
#include <drivers/pit.h>

#define NOTIFY_MAX       4
#define NOTIFY_WIDTH     260
#define NOTIFY_HEIGHT    48
#define NOTIFY_PAD       8
#define NOTIFY_DURATION  10000 
#define NOTIFY_CLOSE_SIZE 14

#define NOTIFY_BG        FB_RGB(28, 28, 28)
#define NOTIFY_BORDER    FB_RGB(70, 70, 70)
#define NOTIFY_TITLE_FG  FB_RGB(255, 255, 255)
#define NOTIFY_MSG_FG    FB_RGB(190, 190, 190)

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

void gui_notify_draw(void)
{
    int x = gui_screen_w - NOTIFY_WIDTH - 10;
    int y = 10;

    for (int i = 0; i < NOTIFY_MAX; i++) {
        if (!notifications[i].active) continue;

        
        fb_fill_rect(x + 3, y + 3, NOTIFY_WIDTH, NOTIFY_HEIGHT, FB_RGB(5, 5, 5));

        
        fb_fill_rect(x, y, NOTIFY_WIDTH, NOTIFY_HEIGHT, NOTIFY_BG);
        fb_draw_rect(x, y, NOTIFY_WIDTH, NOTIFY_HEIGHT, NOTIFY_BORDER);

        
        fb_fill_rect(x + 1, y + 1, 3, NOTIFY_HEIGHT - 2, NOTIFY_BORDER);

        
        int cbx = x + NOTIFY_WIDTH - NOTIFY_CLOSE_SIZE - 4;
        int cby = y + 4;
        fb_fill_rect(cbx, cby, NOTIFY_CLOSE_SIZE, NOTIFY_CLOSE_SIZE, FB_RGB(60, 60, 60));
        fb_draw_string(cbx + 3, cby, "x", FB_RGB(200, 200, 200), FB_RGB(60, 60, 60));

        
        fb_draw_string(x + NOTIFY_PAD + 4, y + 6, notifications[i].title,
                       NOTIFY_TITLE_FG, NOTIFY_BG);

        
        fb_draw_string(x + NOTIFY_PAD + 4, y + 24, notifications[i].message,
                       NOTIFY_MSG_FG, NOTIFY_BG);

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
