#ifndef _BROWSER_LAYOUT_H
#define _BROWSER_LAYOUT_H

#include <stdint.h>
#include <browser/dom.h>
#include <browser/style.h>

#define LAYOUT_MAX_BOXES    1024
#define LAYOUT_MAX_LINKS    128

#define PAINT_FILL_RECT     1
#define PAINT_TEXT           2
#define PAINT_LINE           3

typedef struct {
    int x, y, w, h;
    dom_node_t *node;
    computed_style_t style;
    char text[512];
    int text_len;
} layout_box_t;

typedef struct {
    int x, y, w, h;
    char href[256];
} layout_link_t;

typedef struct {
    uint8_t type;
    int x, y, w, h;
    uint32_t color;
    char text[512];
    int text_len;
    uint32_t bg_color;
    uint8_t font_weight;
    uint8_t text_decoration;
} paint_cmd_t;

#define LAYOUT_MAX_CMDS     2048

typedef struct {
    paint_cmd_t cmds[LAYOUT_MAX_CMDS];
    int cmd_count;

    layout_link_t links[LAYOUT_MAX_LINKS];
    int link_count;

    int content_height;
    int viewport_width;
} layout_result_t;

int layout_compute(dom_document_t *doc, int viewport_w, layout_result_t *result);

#endif
