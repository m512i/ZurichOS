#include <browser/html_parser.h>
#include <browser/dom.h>
#include <string.h>

typedef struct {
    const char *src;
    uint32_t len;
    uint32_t pos;
    dom_document_t *doc;
    dom_node_t *current;
} parser_t;

static inline int at_end(parser_t *p) { return p->pos >= p->len; }
static inline char peek(parser_t *p) { return at_end(p) ? '\0' : p->src[p->pos]; }
static inline char advance(parser_t *p) { return at_end(p) ? '\0' : p->src[p->pos++]; }

static void skip_whitespace(parser_t *p)
{
    while (!at_end(p)) {
        char c = peek(p);
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r')
            p->pos++;
        else
            break;
    }
}

static int is_alpha(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

static int is_alnum(char c)
{
    return is_alpha(c) || (c >= '0' && c <= '9');
}

static int read_name(parser_t *p, char *buf, int max)
{
    int i = 0;
    while (!at_end(p) && i < max - 1) {
        char c = peek(p);
        if (is_alnum(c) || c == '-' || c == '_' || c == '.') {
            buf[i++] = c;
            advance(p);
        } else {
            break;
        }
    }
    buf[i] = '\0';
    return i;
}

static int read_attr_value(parser_t *p, char *buf, int max)
{
    skip_whitespace(p);
    if (at_end(p)) { buf[0] = '\0'; return 0; }

    char quote = peek(p);
    if (quote == '"' || quote == '\'') {
        advance(p);
        int i = 0;
        while (!at_end(p) && i < max - 1) {
            char c = advance(p);
            if (c == quote) break;
            buf[i++] = c;
        }
        buf[i] = '\0';
        return i;
    }

    int i = 0;
    while (!at_end(p) && i < max - 1) {
        char c = peek(p);
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '>' || c == '/') break;
        buf[i++] = advance(p);
    }
    buf[i] = '\0';
    return i;
}

static void skip_comment(parser_t *p)
{
    while (!at_end(p)) {
        if (p->src[p->pos] == '-' && p->pos + 2 < p->len &&
            p->src[p->pos + 1] == '-' && p->src[p->pos + 2] == '>') {
            p->pos += 3;
            return;
        }
        p->pos++;
    }
}

static void skip_raw_content(parser_t *p, const char *end_tag)
{
    int end_len = strlen(end_tag);
    while (!at_end(p)) {
        if (p->src[p->pos] == '<' && p->pos + 1 < p->len && p->src[p->pos + 1] == '/') {
            int match = 1;
            for (int i = 0; i < end_len && p->pos + 2 + i < p->len; i++) {
                char a = p->src[p->pos + 2 + i];
                char b = end_tag[i];
                if (a >= 'A' && a <= 'Z') a += 32;
                if (b >= 'A' && b <= 'Z') b += 32;
                if (a != b) { match = 0; break; }
            }
            if (match) {
                p->pos += 2 + end_len;
                while (!at_end(p) && peek(p) != '>') advance(p);
                if (!at_end(p)) advance(p);
                return;
            }
        }
        p->pos++;
    }
}

static int should_auto_close(uint8_t open_tag, uint8_t new_tag)
{
    if (open_tag == TAG_P && dom_is_block_tag(new_tag) && new_tag != TAG_P)
        return 1;
    if (open_tag == TAG_LI && new_tag == TAG_LI)
        return 1;
    if ((open_tag == TAG_TD || open_tag == TAG_TH) &&
        (new_tag == TAG_TD || new_tag == TAG_TH || new_tag == TAG_TR))
        return 1;
    if (open_tag == TAG_TR && new_tag == TAG_TR)
        return 1;
    return 0;
}

static void parse_open_tag(parser_t *p)
{
    char tag_name[DOM_MAX_TAG];
    read_name(p, tag_name, DOM_MAX_TAG);
    if (tag_name[0] == '\0') {
        while (!at_end(p) && peek(p) != '>') advance(p);
        if (!at_end(p)) advance(p);
        return;
    }

    uint8_t tid = dom_tag_id(tag_name);

    if (p->current && p->current->type == DOM_NODE_ELEMENT) {
        if (should_auto_close(p->current->tag_id, tid)) {
            if (p->current->parent)
                p->current = p->current->parent;
        }
    }

    dom_node_t *elem = dom_create_element(p->doc, tag_name);
    if (!elem) {
        while (!at_end(p) && peek(p) != '>') advance(p);
        if (!at_end(p)) advance(p);
        return;
    }

    int self_closing = 0;
    while (!at_end(p)) {
        skip_whitespace(p);
        char c = peek(p);
        if (c == '>') { advance(p); break; }
        if (c == '/') {
            advance(p);
            self_closing = 1;
            if (peek(p) == '>') { advance(p); break; }
            continue;
        }
        if (!is_alpha(c) && c != '_') { advance(p); continue; }

        char attr_name[DOM_MAX_ATTR_NAME];
        read_name(p, attr_name, DOM_MAX_ATTR_NAME);
        skip_whitespace(p);

        char attr_val[DOM_MAX_ATTR_VAL] = "";
        if (peek(p) == '=') {
            advance(p);
            read_attr_value(p, attr_val, DOM_MAX_ATTR_VAL);
        }

        dom_set_attr(elem, attr_name, attr_val);
    }

    if (p->current) {
        dom_append_child(p->current, elem);
    } else {
        p->doc->root = elem;
    }

    if (self_closing || dom_is_void_tag(tid)) {
        return;
    }

    if (tid == TAG_SCRIPT) {
        skip_raw_content(p, "script");
        return;
    }
    if (tid == TAG_STYLE) {
        skip_raw_content(p, "style");
        return;
    }

    p->current = elem;
}

static void parse_close_tag(parser_t *p)
{
    char tag_name[DOM_MAX_TAG];
    read_name(p, tag_name, DOM_MAX_TAG);

    while (!at_end(p) && peek(p) != '>') advance(p);
    if (!at_end(p)) advance(p);

    if (tag_name[0] == '\0') return;

    uint8_t tid = dom_tag_id(tag_name);

    dom_node_t *n = p->current;
    while (n) {
        if (n->type == DOM_NODE_ELEMENT && n->tag_id == tid) {
            p->current = n->parent;
            return;
        }
        n = n->parent;
    }
}

static void parse_text(parser_t *p)
{
    char buf[DOM_MAX_TEXT];
    int i = 0;

    while (!at_end(p) && peek(p) != '<' && i < DOM_MAX_TEXT - 1) {
        char c = advance(p);
        if (c == '&') {
            if (p->pos + 3 <= p->len && strncmp(&p->src[p->pos], "lt;", 3) == 0) {
                buf[i++] = '<'; p->pos += 3;
            } else if (p->pos + 3 <= p->len && strncmp(&p->src[p->pos], "gt;", 3) == 0) {
                buf[i++] = '>'; p->pos += 3;
            } else if (p->pos + 4 <= p->len && strncmp(&p->src[p->pos], "amp;", 4) == 0) {
                buf[i++] = '&'; p->pos += 4;
            } else if (p->pos + 5 <= p->len && strncmp(&p->src[p->pos], "quot;", 5) == 0) {
                buf[i++] = '"'; p->pos += 5;
            } else if (p->pos + 5 <= p->len && strncmp(&p->src[p->pos], "apos;", 5) == 0) {
                buf[i++] = '\''; p->pos += 5;
            } else if (p->pos + 5 <= p->len && strncmp(&p->src[p->pos], "nbsp;", 5) == 0) {
                buf[i++] = ' '; p->pos += 5;
            } else {
                buf[i++] = '&'; /* unknown entity, keep literal */
            }
        } else {
            buf[i++] = c;
        }
    }
    buf[i] = '\0';

    int in_pre = 0;
    dom_node_t *check = p->current;
    while (check) {
        if (check->tag_id == TAG_PRE) { in_pre = 1; break; }
        check = check->parent;
    }

    if (!in_pre) {
        char collapsed[DOM_MAX_TEXT];
        int j = 0, prev_space = 0;
        for (int k = 0; buf[k]; k++) {
            char c = buf[k];
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
                if (!prev_space && j > 0) {
                    collapsed[j++] = ' ';
                    prev_space = 1;
                } else if (j == 0) {
                    prev_space = 1;
                }
            } else {
                collapsed[j++] = c;
                prev_space = 0;
            }
        }
        collapsed[j] = '\0';

        if (j == 0 || (j == 1 && collapsed[0] == ' ')) return;

        strcpy(buf, collapsed);
    }

    if (buf[0] == '\0') return;

    dom_node_t *text = dom_create_text(p->doc, buf);
    if (text && p->current) {
        dom_append_child(p->current, text);
    }
}

static void extract_title(dom_node_t *node, dom_document_t *doc)
{
    if (!node) return;
    if (node->type == DOM_NODE_ELEMENT && node->tag_id == TAG_TITLE) {
        doc->title[0] = '\0';
        for (int i = 0; i < node->child_count; i++) {
            if (node->children[i]->type == DOM_NODE_TEXT) {
                int cur = strlen(doc->title);
                int rem = (int)sizeof(doc->title) - cur - 1;
                if (rem > 0) {
                    strncpy(doc->title + cur, node->children[i]->text, rem);
                    doc->title[sizeof(doc->title) - 1] = '\0';
                }
            }
        }
        return;
    }
    for (int i = 0; i < node->child_count; i++) {
        extract_title(node->children[i], doc);
    }
}

int html_parse(const char *html, uint32_t length, dom_document_t *doc)
{
    dom_init(doc);

    parser_t parser;
    parser.src = html;
    parser.len = length;
    parser.pos = 0;
    parser.doc = doc;
    parser.current = NULL;

    dom_node_t *root = dom_create_element(doc, "html");
    if (!root) return -1;
    doc->root = root;
    parser.current = root;

    while (!at_end(&parser)) {
        if (peek(&parser) == '<') {
            advance(&parser);

            if (peek(&parser) == '!') {
                advance(&parser);
                if (peek(&parser) == '-' && parser.pos + 1 < parser.len &&
                    parser.src[parser.pos + 1] == '-') {
                    parser.pos += 2;
                    skip_comment(&parser);
                    continue;
                }
                while (!at_end(&parser) && peek(&parser) != '>') advance(&parser);
                if (!at_end(&parser)) advance(&parser);
                continue;
            }

            if (peek(&parser) == '/') {
                advance(&parser);
                parse_close_tag(&parser);
                continue;
            }

            if (is_alpha(peek(&parser))) {
                parse_open_tag(&parser);
                continue;
            }

            continue;
        }

        parse_text(&parser);
    }

    extract_title(doc->root, doc);

    return 0;
}
