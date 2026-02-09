#ifndef _GUI_CURSOR_H
#define _GUI_CURSOR_H

#include <stdint.h>

#define CURSOR_ARROW        0
#define CURSOR_HAND         1
#define CURSOR_TEXT         2
#define CURSOR_RESIZE_H     3   
#define CURSOR_RESIZE_V     4   
#define CURSOR_RESIZE_DIAG  5   
#define CURSOR_MOVE         6   
#define CURSOR_STATE_COUNT  7

#define CURSOR_W  16
#define CURSOR_H  20

typedef struct {
    uint8_t data[CURSOR_H][CURSOR_W];
    int hot_x;  
    int hot_y;  
} cursor_def_t;

void gui_cursor_init(void);
void gui_cursor_set_state(int state);
int  gui_cursor_get_state(void);
const cursor_def_t *gui_cursor_get_current(void);

void gui_cursor_draw(uint32_t *buf, uint32_t pitch, int x, int y, int screen_w, int screen_h);

#endif
