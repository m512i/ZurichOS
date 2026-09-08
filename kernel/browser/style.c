/* ZurichOS Browser - Style Resolver
 * Default tag-based styling + inline style="" parsing
 */

#include <browser/style.h>
#include <browser/dom.h>
#include <drivers/framebuffer.h>
#include <string.h>

#define COL_BLACK       FB_RGB(0, 0, 0)
#define COL_WHITE       FB_RGB(255, 255, 255)
#define COL_LINK        FB_RGB(51, 102, 204)
#define COL_HEADING     FB_RGB(30, 30, 30)
#define COL_CODE_BG     FB_RGB(240, 240, 240)
#define COL_QUOTE_BG    FB_RGB(245, 245, 245)
#define COL_HR          FB_RGB(180, 180, 180)
#define COL_TRANSPARENT 0

static void style_default_text(computed_style_t *s)
{
    s->color = COL_BLACK;
    s->background_color = COL_TRANSPARENT;
    s->display = DISPLAY_INLINE;
    s->font_size = 16;
    s->font_weight = FONT_WEIGHT_NORMAL;
    s->font_style = FONT_STYLE_NORMAL;
    s->text_decoration = TEXT_DECOR_NONE;
    s->margin_top = 0;
    s->margin_bottom = 0;
    s->margin_left = 0;
    s->margin_right = 0;
    s->padding_top = 0;
    s->padding_bottom = 0;
    s->padding_left = 0;
    s->padding_right = 0;
}

static void style_for_tag(uint8_t tag_id, computed_style_t *s)
{
    style_default_text(s);

    switch (tag_id) {
        case TAG_HTML:
        case TAG_BODY:
            s->display = DISPLAY_BLOCK;
            s->margin_top = 8;
            s->margin_left = 8;
            s->margin_right = 8;
            s->margin_bottom = 8;
            break;

        case TAG_HEAD:
        case TAG_TITLE:
        case TAG_META:
        case TAG_LINK:
        case TAG_STYLE:
        case TAG_SCRIPT:
            s->display = DISPLAY_NONE;
            break;

        case TAG_H1:
            s->display = DISPLAY_BLOCK;
            s->font_size = 32;
            s->font_weight = FONT_WEIGHT_BOLD;
            s->color = COL_HEADING;
            s->margin_top = 21;
            s->margin_bottom = 21;
            break;
        case TAG_H2:
            s->display = DISPLAY_BLOCK;
            s->font_size = 24;
            s->font_weight = FONT_WEIGHT_BOLD;
            s->color = COL_HEADING;
            s->margin_top = 19;
            s->margin_bottom = 19;
            break;
        case TAG_H3:
            s->display = DISPLAY_BLOCK;
            s->font_size = 19;
            s->font_weight = FONT_WEIGHT_BOLD;
            s->color = COL_HEADING;
            s->margin_top = 18;
            s->margin_bottom = 18;
            break;
        case TAG_H4:
            s->display = DISPLAY_BLOCK;
            s->font_size = 16;
            s->font_weight = FONT_WEIGHT_BOLD;
            s->color = COL_HEADING;
            s->margin_top = 21;
            s->margin_bottom = 21;
            break;
        case TAG_H5:
            s->display = DISPLAY_BLOCK;
            s->font_size = 13;
            s->font_weight = FONT_WEIGHT_BOLD;
            s->color = COL_HEADING;
            s->margin_top = 22;
            s->margin_bottom = 22;
            break;
        case TAG_H6:
            s->display = DISPLAY_BLOCK;
            s->font_size = 11;
            s->font_weight = FONT_WEIGHT_BOLD;
            s->color = COL_HEADING;
            s->margin_top = 24;
            s->margin_bottom = 24;
            break;

        case TAG_P:
            s->display = DISPLAY_BLOCK;
            s->margin_top = 16;
            s->margin_bottom = 16;
            break;

        case TAG_DIV:
        case TAG_HEADER:
        case TAG_FOOTER:
        case TAG_NAV:
        case TAG_MAIN:
        case TAG_SECTION:
        case TAG_ARTICLE:
        case TAG_FORM:
            s->display = DISPLAY_BLOCK;
            break;

        case TAG_SPAN:
            s->display = DISPLAY_INLINE;
            break;

        case TAG_A:
            s->display = DISPLAY_INLINE;
            s->color = COL_LINK;
            s->text_decoration = TEXT_DECOR_UNDERLINE;
            break;

        case TAG_B:
        case TAG_STRONG:
            s->display = DISPLAY_INLINE;
            s->font_weight = FONT_WEIGHT_BOLD;
            break;

        case TAG_I:
        case TAG_EM:
            s->display = DISPLAY_INLINE;
            s->font_style = FONT_STYLE_ITALIC;
            break;

        case TAG_U:
            s->display = DISPLAY_INLINE;
            s->text_decoration = TEXT_DECOR_UNDERLINE;
            break;

        case TAG_UL:
        case TAG_OL:
            s->display = DISPLAY_BLOCK;
            s->margin_top = 16;
            s->margin_bottom = 16;
            s->padding_left = 40;
            break;

        case TAG_LI:
            s->display = DISPLAY_BLOCK;
            s->margin_top = 4;
            s->margin_bottom = 4;
            break;

        case TAG_BR:
            s->display = DISPLAY_INLINE;
            break;

        case TAG_HR:
            s->display = DISPLAY_BLOCK;
            s->margin_top = 8;
            s->margin_bottom = 8;
            s->background_color = COL_HR;
            break;

        case TAG_PRE:
            s->display = DISPLAY_BLOCK;
            s->font_size = 14;
            s->background_color = COL_CODE_BG;
            s->padding_top = 8;
            s->padding_bottom = 8;
            s->padding_left = 8;
            s->padding_right = 8;
            s->margin_top = 16;
            s->margin_bottom = 16;
            break;

        case TAG_CODE:
            s->display = DISPLAY_INLINE;
            s->font_size = 14;
            s->background_color = COL_CODE_BG;
            s->padding_left = 3;
            s->padding_right = 3;
            break;

        case TAG_BLOCKQUOTE:
            s->display = DISPLAY_BLOCK;
            s->background_color = COL_QUOTE_BG;
            s->margin_top = 16;
            s->margin_bottom = 16;
            s->margin_left = 20;
            s->padding_top = 8;
            s->padding_bottom = 8;
            s->padding_left = 16;
            s->padding_right = 8;
            break;

        case TAG_TABLE:
            s->display = DISPLAY_BLOCK;
            s->margin_top = 8;
            s->margin_bottom = 8;
            break;
        case TAG_TR:
            s->display = DISPLAY_BLOCK;
            break;
        case TAG_TD:
        case TAG_TH:
            s->display = DISPLAY_INLINE;
            s->padding_left = 8;
            s->padding_right = 8;
            if (tag_id == TAG_TH) s->font_weight = FONT_WEIGHT_BOLD;
            break;

        case TAG_IMG:
            s->display = DISPLAY_INLINE;
            break;

        default:
            if (dom_is_block_tag(tag_id))
                s->display = DISPLAY_BLOCK;
            else
                s->display = DISPLAY_INLINE;
            break;
    }
}

static int hex_digit(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

uint32_t style_parse_color(const char *str)
{
    if (!str || !*str) return COL_BLACK;

    while (*str == ' ') str++;

    if (str[0] == '#') {
        str++;
        int len = strlen(str);
        if (len >= 6) {
            int r = (hex_digit(str[0]) << 4) | hex_digit(str[1]);
            int g = (hex_digit(str[2]) << 4) | hex_digit(str[3]);
            int b = (hex_digit(str[4]) << 4) | hex_digit(str[5]);
            return FB_RGB(r, g, b);
        } else if (len >= 3) {
            int r = hex_digit(str[0]); r = (r << 4) | r;
            int g = hex_digit(str[1]); g = (g << 4) | g;
            int b = hex_digit(str[2]); b = (b << 4) | b;
            return FB_RGB(r, g, b);
        }
    }

    if (strcmp(str, "black") == 0)   return FB_RGB(0, 0, 0);
    if (strcmp(str, "white") == 0)   return FB_RGB(255, 255, 255);
    if (strcmp(str, "red") == 0)     return FB_RGB(255, 0, 0);
    if (strcmp(str, "green") == 0)   return FB_RGB(0, 128, 0);
    if (strcmp(str, "blue") == 0)    return FB_RGB(0, 0, 255);
    if (strcmp(str, "yellow") == 0)  return FB_RGB(255, 255, 0);
    if (strcmp(str, "cyan") == 0)    return FB_RGB(0, 255, 255);
    if (strcmp(str, "magenta") == 0) return FB_RGB(255, 0, 255);
    if (strcmp(str, "gray") == 0 || strcmp(str, "grey") == 0)
        return FB_RGB(128, 128, 128);
    if (strcmp(str, "orange") == 0)  return FB_RGB(255, 165, 0);
    if (strcmp(str, "purple") == 0)  return FB_RGB(128, 0, 128);
    if (strcmp(str, "pink") == 0)    return FB_RGB(255, 192, 203);
    if (strcmp(str, "brown") == 0)   return FB_RGB(139, 69, 19);
    if (strcmp(str, "navy") == 0)    return FB_RGB(0, 0, 128);
    if (strcmp(str, "teal") == 0)    return FB_RGB(0, 128, 128);
    if (strcmp(str, "silver") == 0)  return FB_RGB(192, 192, 192);
    if (strcmp(str, "lime") == 0)    return FB_RGB(0, 255, 0);
    if (strcmp(str, "maroon") == 0)  return FB_RGB(128, 0, 0);
    if (strcmp(str, "olive") == 0)   return FB_RGB(128, 128, 0);
    if (strcmp(str, "aqua") == 0)    return FB_RGB(0, 255, 255);

    if (strncmp(str, "rgb(", 4) == 0) {
        str += 4;
        int r = 0, g = 0, b = 0;
        while (*str >= '0' && *str <= '9') { r = r * 10 + (*str - '0'); str++; }
        while (*str == ',' || *str == ' ') str++;
        while (*str >= '0' && *str <= '9') { g = g * 10 + (*str - '0'); str++; }
        while (*str == ',' || *str == ' ') str++;
        while (*str >= '0' && *str <= '9') { b = b * 10 + (*str - '0'); str++; }
        if (r > 255) r = 255;
        if (g > 255) g = 255;
        if (b > 255) b = 255;
        return FB_RGB(r, g, b);
    }

    return COL_BLACK;
}

static void parse_inline_style(const char *style_str, computed_style_t *s)
{
    if (!style_str) return;

    const char *p = style_str;
    char prop[64], val[128];

    while (*p) {
        while (*p == ' ' || *p == ';' || *p == '\t' || *p == '\n') p++;
        if (!*p) break;

        int i = 0;
        while (*p && *p != ':' && *p != ';' && i < 63) {
            prop[i++] = *p++;
        }
        prop[i] = '\0';
        while (i > 0 && (prop[i-1] == ' ' || prop[i-1] == '\t')) prop[--i] = '\0';

        if (*p != ':') continue;
        p++;

        while (*p == ' ' || *p == '\t') p++;

        i = 0;
        while (*p && *p != ';' && i < 127) {
            val[i++] = *p++;
        }
        val[i] = '\0';
        while (i > 0 && (val[i-1] == ' ' || val[i-1] == '\t')) val[--i] = '\0';

        if (strcmp(prop, "color") == 0) {
            s->color = style_parse_color(val);
        } else if (strcmp(prop, "background-color") == 0 || strcmp(prop, "background") == 0) {
            s->background_color = style_parse_color(val);
        } else if (strcmp(prop, "font-size") == 0) {
            int sz = 0;
            const char *v = val;
            while (*v >= '0' && *v <= '9') { sz = sz * 10 + (*v - '0'); v++; }
            if (sz > 0 && sz <= 72) s->font_size = (uint8_t)sz;
        } else if (strcmp(prop, "font-weight") == 0) {
            if (strcmp(val, "bold") == 0 || strcmp(val, "700") == 0 || strcmp(val, "800") == 0 || strcmp(val, "900") == 0)
                s->font_weight = FONT_WEIGHT_BOLD;
            else
                s->font_weight = FONT_WEIGHT_NORMAL;
        } else if (strcmp(prop, "text-decoration") == 0) {
            if (strcmp(val, "underline") == 0)
                s->text_decoration = TEXT_DECOR_UNDERLINE;
            else if (strcmp(val, "none") == 0)
                s->text_decoration = TEXT_DECOR_NONE;
        } else if (strcmp(prop, "display") == 0) {
            if (strcmp(val, "block") == 0) s->display = DISPLAY_BLOCK;
            else if (strcmp(val, "inline") == 0) s->display = DISPLAY_INLINE;
            else if (strcmp(val, "none") == 0) s->display = DISPLAY_NONE;
        } else if (strcmp(prop, "margin") == 0) {
            int m = 0;
            const char *v = val;
            while (*v >= '0' && *v <= '9') { m = m * 10 + (*v - '0'); v++; }
            s->margin_top = s->margin_bottom = s->margin_left = s->margin_right = (int16_t)m;
        } else if (strcmp(prop, "padding") == 0) {
            int m = 0;
            const char *v = val;
            while (*v >= '0' && *v <= '9') { m = m * 10 + (*v - '0'); v++; }
            s->padding_top = s->padding_bottom = s->padding_left = s->padding_right = (int16_t)m;
        } else if (strcmp(prop, "margin-top") == 0) {
            int m = 0; const char *v = val;
            while (*v >= '0' && *v <= '9') { m = m * 10 + (*v - '0'); v++; }
            s->margin_top = (int16_t)m;
        } else if (strcmp(prop, "margin-bottom") == 0) {
            int m = 0; const char *v = val;
            while (*v >= '0' && *v <= '9') { m = m * 10 + (*v - '0'); v++; }
            s->margin_bottom = (int16_t)m;
        } else if (strcmp(prop, "margin-left") == 0) {
            int m = 0; const char *v = val;
            while (*v >= '0' && *v <= '9') { m = m * 10 + (*v - '0'); v++; }
            s->margin_left = (int16_t)m;
        } else if (strcmp(prop, "margin-right") == 0) {
            int m = 0; const char *v = val;
            while (*v >= '0' && *v <= '9') { m = m * 10 + (*v - '0'); v++; }
            s->margin_right = (int16_t)m;
        }
    }
}

void style_resolve(dom_node_t *node, computed_style_t *out)
{
    if (!node || !out) return;

    if (node->type == DOM_NODE_TEXT) {
        if (node->parent) {
            style_resolve(node->parent, out);
        } else {
            style_default_text(out);
        }
        out->display = DISPLAY_INLINE;
        return;
    }

    style_for_tag(node->tag_id, out);

    if (node->tag_id != TAG_A && node->parent) {
        computed_style_t parent_style;
        style_resolve(node->parent, &parent_style);
        if (out->color == COL_BLACK && parent_style.color != COL_BLACK) {
            out->color = parent_style.color;
        }
    }

    const char *inline_style = dom_get_attr(node, "style");
    if (inline_style) {
        parse_inline_style(inline_style, out);
    }
}
