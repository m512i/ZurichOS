#ifndef _BROWSER_STYLE_H
#define _BROWSER_STYLE_H

#include <stdint.h>
#include <browser/dom.h>

#define DISPLAY_BLOCK   0
#define DISPLAY_INLINE  1
#define DISPLAY_NONE    2

#define TEXT_DECOR_NONE      0
#define TEXT_DECOR_UNDERLINE 1

#define FONT_WEIGHT_NORMAL  0
#define FONT_WEIGHT_BOLD    1

#define FONT_STYLE_NORMAL   0
#define FONT_STYLE_ITALIC   1

typedef struct {
    uint32_t color;
    uint32_t background_color;
    uint8_t  display;
    uint8_t  font_size;
    uint8_t  font_weight;
    uint8_t  font_style;
    uint8_t  text_decoration;
    int16_t  margin_top;
    int16_t  margin_bottom;
    int16_t  margin_left;
    int16_t  margin_right;
    int16_t  padding_top;
    int16_t  padding_bottom;
    int16_t  padding_left;
    int16_t  padding_right;
} computed_style_t;

void style_resolve(dom_node_t *node, computed_style_t *out);
uint32_t style_parse_color(const char *str);

#endif
