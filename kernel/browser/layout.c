#include <browser/layout.h>
#include <browser/dom.h>
#include <browser/style.h>
#include <string.h>

#define FONT_W  8
#define FONT_H  16

typedef struct {
    int x, y;
    int line_height;
    int avail_w;
    int left_margin;
    layout_result_t *result;
} layout_ctx_t;

static void emit_fill_rect(layout_ctx_t *ctx, int x, int y, int w, int h, uint32_t color)
{
    if (ctx->result->cmd_count >= LAYOUT_MAX_CMDS) return;
    paint_cmd_t *cmd = &ctx->result->cmds[ctx->result->cmd_count++];
    cmd->type = PAINT_FILL_RECT;
    cmd->x = x;
    cmd->y = y;
    cmd->w = w;
    cmd->h = h;
    cmd->color = color;
    cmd->text_len = 0;
    cmd->bg_color = 0;
    cmd->font_weight = 0;
    cmd->text_decoration = 0;
}

static void emit_text(layout_ctx_t *ctx, int x, int y, const char *text, int len,
                      uint32_t color, uint32_t bg, uint8_t weight, uint8_t decor)
{
    if (ctx->result->cmd_count >= LAYOUT_MAX_CMDS) return;
    paint_cmd_t *cmd = &ctx->result->cmds[ctx->result->cmd_count++];
    cmd->type = PAINT_TEXT;
    cmd->x = x;
    cmd->y = y;
    cmd->w = len * FONT_W;
    cmd->h = FONT_H;
    cmd->color = color;
    cmd->bg_color = bg;
    cmd->font_weight = weight;
    cmd->text_decoration = decor;
    if (len > 511) len = 511;
    memcpy(cmd->text, text, len);
    cmd->text[len] = '\0';
    cmd->text_len = len;
}

static void emit_line(layout_ctx_t *ctx, int x1, int y1, int x2, int y2, uint32_t color)
{
    if (ctx->result->cmd_count >= LAYOUT_MAX_CMDS) return;
    paint_cmd_t *cmd = &ctx->result->cmds[ctx->result->cmd_count++];
    cmd->type = PAINT_LINE;
    cmd->x = x1;
    cmd->y = y1;
    cmd->w = x2 - x1;
    cmd->h = y2 - y1;
    cmd->color = color;
    cmd->text_len = 0;
    cmd->bg_color = 0;
    cmd->font_weight = 0;
    cmd->text_decoration = 0;
}

static void add_link(layout_ctx_t *ctx, int x, int y, int w, int h, const char *href)
{
    if (ctx->result->link_count >= LAYOUT_MAX_LINKS) return;
    layout_link_t *link = &ctx->result->links[ctx->result->link_count++];
    link->x = x;
    link->y = y;
    link->w = w;
    link->h = h;
    strncpy(link->href, href, 255);
    link->href[255] = '\0';
}

static void newline(layout_ctx_t *ctx)
{
    if (ctx->line_height == 0) ctx->line_height = FONT_H;
    ctx->y += ctx->line_height;
    ctx->x = ctx->left_margin;
    ctx->line_height = 0;
}

static void layout_text(layout_ctx_t *ctx, dom_node_t *node, computed_style_t *style)
{
    const char *text = node->text;
    int len = strlen(text);
    if (len == 0) return;

    int char_w = FONT_W;
    int char_h = FONT_H;
    (void)char_h;

    const char *href = NULL;
    dom_node_t *parent = node->parent;
    while (parent) {
        if (parent->tag_id == TAG_A) {
            href = dom_get_attr(parent, "href");
            break;
        }
        parent = parent->parent;
    }

    int i = 0;
    while (i < len) {
        int word_start = i;
        int word_end = i;

        if (text[i] == ' ') {
            word_end = i + 1;
        } else {
            while (word_end < len && text[word_end] != ' ') word_end++;
        }

        int word_len = word_end - word_start;
        int word_px = word_len * char_w;

        if (ctx->x + word_px > ctx->left_margin + ctx->avail_w && ctx->x > ctx->left_margin) {
            newline(ctx);
        }

        if (word_len > 0 && !(word_len == 1 && text[word_start] == ' ' && ctx->x == ctx->left_margin)) {
            if (style->background_color != 0) {
                emit_fill_rect(ctx, ctx->x, ctx->y, word_px, FONT_H, style->background_color);
            }

            emit_text(ctx, ctx->x, ctx->y, &text[word_start], word_len,
                      style->color, 0, style->font_weight, style->text_decoration);

            if (style->text_decoration == TEXT_DECOR_UNDERLINE) {
                emit_line(ctx, ctx->x, ctx->y + FONT_H - 1,
                         ctx->x + word_px, ctx->y + FONT_H - 1, style->color);
            }

            if (href) {
                add_link(ctx, ctx->x, ctx->y, word_px, FONT_H, href);
            }

            ctx->x += word_px;
            if (FONT_H > ctx->line_height) ctx->line_height = FONT_H;
        }

        i = word_end;
    }
}

static void layout_node(layout_ctx_t *ctx, dom_node_t *node);

static void layout_element(layout_ctx_t *ctx, dom_node_t *node)
{
    computed_style_t style;
    style_resolve(node, &style);

    if (style.display == DISPLAY_NONE) return;

    if (node->tag_id == TAG_BR) {
        newline(ctx);
        return;
    }

    if (node->tag_id == TAG_HR) {
        if (ctx->x > ctx->left_margin) newline(ctx);
        ctx->y += style.margin_top;
        emit_fill_rect(ctx, ctx->left_margin + 4, ctx->y, ctx->avail_w - 8, 2, style.background_color);
        ctx->y += 2 + style.margin_bottom;
        ctx->x = ctx->left_margin;
        return;
    }

    int is_block = (style.display == DISPLAY_BLOCK);

    if (is_block) {
        if (ctx->x > ctx->left_margin) newline(ctx);

        ctx->y += style.margin_top;

        int saved_left = ctx->left_margin;
        int saved_avail = ctx->avail_w;

        ctx->left_margin += style.margin_left + style.padding_left;
        ctx->avail_w -= (style.margin_left + style.margin_right +
                         style.padding_left + style.padding_right);
        if (ctx->avail_w < 40) ctx->avail_w = 40;
        ctx->x = ctx->left_margin;

        int bg_y_start = ctx->y;

        ctx->y += style.padding_top;

        if (node->tag_id == TAG_LI) {
            int is_ordered = 0;
            int item_num = 1;
            if (node->parent && node->parent->tag_id == TAG_OL) {
                is_ordered = 1;
                for (int i = 0; i < node->parent->child_count; i++) {
                    if (node->parent->children[i] == node) break;
                    if (node->parent->children[i]->tag_id == TAG_LI) item_num++;
                }
            }

            if (is_ordered) {
                char num_buf[8];
                int n = item_num, ni = 0;
                char tmp[8];
                if (n == 0) { tmp[ni++] = '0'; }
                else { while (n > 0) { tmp[ni++] = '0' + (n % 10); n /= 10; } }
                for (int j = 0; j < ni; j++) num_buf[j] = tmp[ni - 1 - j];
                num_buf[ni] = '.';
                num_buf[ni + 1] = '\0';
                emit_text(ctx, ctx->left_margin - 24, ctx->y, num_buf, ni + 1,
                         style.color, 0, FONT_WEIGHT_NORMAL, TEXT_DECOR_NONE);
            } else {
                emit_text(ctx, ctx->left_margin - 16, ctx->y, "\x07", 1,
                         style.color, 0, FONT_WEIGHT_NORMAL, TEXT_DECOR_NONE);
            }
        }

        for (int i = 0; i < node->child_count; i++) {
            layout_node(ctx, node->children[i]);
        }

        if (ctx->x > ctx->left_margin) newline(ctx);

        ctx->y += style.padding_bottom;

        if (style.background_color != 0) {
            int bg_h = ctx->y - bg_y_start;
            if (bg_h > 0) {
                /* Insert bg rect before children's paint commands */
                /* For simplicity, just emit it (it will overdraw, but that's ok for now) */
                /* TODO: proper z-ordering */
            }
        }

        ctx->y += style.margin_bottom;

        ctx->left_margin = saved_left;
        ctx->avail_w = saved_avail;
        ctx->x = ctx->left_margin;
    } else {
        for (int i = 0; i < node->child_count; i++) {
            layout_node(ctx, node->children[i]);
        }
        if (ctx->x > ctx->left_margin) {
            ctx->x += FONT_W;
        }
    }
}

static void layout_node(layout_ctx_t *ctx, dom_node_t *node)
{
    if (!node) return;

    if (node->type == DOM_NODE_TEXT) {
        computed_style_t style;
        style_resolve(node, &style);
        layout_text(ctx, node, &style);
        return;
    }

    if (node->type == DOM_NODE_ELEMENT) {
        layout_element(ctx, node);
        return;
    }
}

int layout_compute(dom_document_t *doc, int viewport_w, layout_result_t *result)
{
    if (!doc || !doc->root || !result) return -1;

    memset(result, 0, sizeof(layout_result_t));
    result->viewport_width = viewport_w;

    layout_ctx_t ctx;
    ctx.x = 0;
    ctx.y = 0;
    ctx.line_height = 0;
    ctx.avail_w = viewport_w;
    ctx.left_margin = 0;
    ctx.result = result;

    layout_node(&ctx, doc->root);

    if (ctx.x > ctx.left_margin) {
        ctx.y += ctx.line_height;
    }

    result->content_height = ctx.y + 16;
    return 0;
}
