/* ZurichOS Browser - GUI Window
 * Address bar, viewport rendering, scrolling, link navigation
 */

#include <browser/browser.h>
#include <browser/dom.h>
#include <browser/html_parser.h>
#include <browser/style.h>
#include <browser/layout.h>
#include <browser/http.h>
#include <gui/gui.h>
#include <gui/gui_internal.h>
#include <drivers/framebuffer.h>
#include <drivers/serial.h>
#include <fs/vfs.h>
#include <mm/heap.h>
#include <string.h>

#define ADDR_BAR_H      28
#define ADDR_BAR_PAD    4
#define ADDR_BAR_BG     FB_RGB(48, 48, 48)
#define ADDR_BAR_FG     FB_RGB(220, 220, 220)
#define ADDR_BAR_BORDER FB_RGB(70, 70, 70)
#define ADDR_BAR_FOCUS  FB_RGB(100, 140, 200)
#define PAGE_BG         FB_RGB(255, 255, 255)
#define SCROLL_BG       FB_RGB(60, 60, 60)
#define SCROLL_THUMB    FB_RGB(120, 120, 120)
#define SCROLL_W        12
#define STATUS_H        20
#define STATUS_BG       FB_RGB(40, 40, 40)
#define STATUS_FG       FB_RGB(160, 160, 160)

#define URL_MAX         512
#define ADDR_BUF_MAX    512

typedef struct {
    int win_id;

    char url[URL_MAX];
    char addr_buf[ADDR_BUF_MAX];
    int addr_pos;
    int addr_focused;

    dom_document_t *doc;
    layout_result_t *layout;

    int scroll_y;
    int viewport_w;
    int viewport_h;

    char status[256];

    char history[16][URL_MAX];
    int history_count;
    int history_pos;

    char hover_link[256];
} browser_state_t;

static browser_state_t *g_browser = NULL;

/* Forward declarations */
static void browser_paint(int win_id, int cx, int cy, int cw, int ch);
static void browser_key(int win_id, key_event_t *ev);
static void browser_mouse(int win_id, int type, int x, int y, int btn);
static void browser_destroy(int win_id);
static void browser_resize(int win_id, int new_w, int new_h);
static void browser_load_url(browser_state_t *b, const char *url);

static void addr_set(browser_state_t *b, const char *url)
{
    strncpy(b->addr_buf, url, ADDR_BUF_MAX - 1);
    b->addr_buf[ADDR_BUF_MAX - 1] = '\0';
    b->addr_pos = strlen(b->addr_buf);
}

static char *load_file(const char *path, uint32_t *out_len)
{
    vfs_node_t *node = vfs_lookup(path);
    if (!node) return NULL;
    if (node->length == 0) return NULL;

    uint32_t size = node->length;
    if (size > 256 * 1024) size = 256 * 1024; /* 256KB max */

    char *buf = kmalloc(size + 1);
    if (!buf) return NULL;

    int bytes = vfs_read(node, 0, size, (uint8_t *)buf);
    if (bytes <= 0) {
        kfree(buf);
        return NULL;
    }
    buf[bytes] = '\0';
    if (out_len) *out_len = (uint32_t)bytes;
    return buf;
}

static const char *url_file_path(const char *url)
{
    if (strncmp(url, "file:///", 8) == 0) return url + 7;
    if (strncmp(url, "file://", 7) == 0) return url + 7;
    if (url[0] == '/') return url;
    return NULL;
}

static void history_push(browser_state_t *b, const char *url)
{
    if (b->history_count > 0 && b->history_pos >= 0 &&
        strcmp(b->history[b->history_pos], url) == 0)
        return;

    b->history_pos++;
    if (b->history_pos >= 16) b->history_pos = 15;
    b->history_count = b->history_pos + 1;
    strncpy(b->history[b->history_pos], url, URL_MAX - 1);
    b->history[b->history_pos][URL_MAX - 1] = '\0';
}

static void browser_go_back(browser_state_t *b)
{
    if (b->history_pos > 0) {
        b->history_pos--;
        browser_load_url(b, b->history[b->history_pos]);
    }
}

static void browser_go_forward(browser_state_t *b)
{
    if (b->history_pos < b->history_count - 1) {
        b->history_pos++;
        browser_load_url(b, b->history[b->history_pos]);
    }
}

static void resolve_url(const char *base, const char *href, char *out, int max)
{
    if (!href || !href[0]) {
        strncpy(out, base, max - 1);
        out[max - 1] = '\0';
        return;
    }

    if (strncmp(href, "http://", 7) == 0 || strncmp(href, "https://", 8) == 0 ||
        strncmp(href, "file://", 7) == 0) {
        strncpy(out, href, max - 1);
        out[max - 1] = '\0';
        return;
    }

    if (href[0] == '/') {
        if (strncmp(base, "file://", 7) == 0) {
            strncpy(out, "file://", max - 1);
            out[max - 1] = '\0';
            int olen = strlen(out);
            strncpy(out + olen, href, max - olen - 1);
            out[max - 1] = '\0';
        } else {
            strncpy(out, href, max - 1);
            out[max - 1] = '\0';
        }
        return;
    }

    strncpy(out, base, max - 1);
    out[max - 1] = '\0';

    int last_slash = -1;
    for (int i = 0; out[i]; i++) {
        if (out[i] == '/') last_slash = i;
    }
    if (last_slash >= 0) {
        out[last_slash + 1] = '\0';
    }
    int olen = strlen(out);
    strncpy(out + olen, href, max - olen - 1);
    out[max - 1] = '\0';
}


static void browser_load_url(browser_state_t *b, const char *url)
{
    strncpy(b->url, url, URL_MAX - 1);
    b->url[URL_MAX - 1] = '\0';
    addr_set(b, url);
    b->scroll_y = 0;
    b->hover_link[0] = '\0';

    if (b->doc) { kfree(b->doc); b->doc = NULL; }
    if (b->layout) { kfree(b->layout); b->layout = NULL; }

    const char *file_path = url_file_path(url);
    char *html_data = NULL;
    uint32_t html_len = 0;

    if (file_path) {
        html_data = load_file(file_path, &html_len);
        if (!html_data) {
            strcpy(b->status, "Error: File not found");
            gui_invalidate(b->win_id);
            return;
        }
    } else if (strncmp(url, "https://", 8) == 0) {
        static const char https_err[] =
            "<html><body><h2>HTTPS Required</h2>"
            "<p>This site requires HTTPS which is not yet supported.</p>"
            "<p>Try a plain HTTP site instead:</p>"
            "<ul><li><b>http://example.com</b></li>"
            "<li><b>http://info.cern.ch</b></li>"
            "<li><b>http://neverssl.com</b></li></ul>"
            "</body></html>";
        html_data = kmalloc(sizeof(https_err));
        if (html_data) {
            memcpy(html_data, https_err, sizeof(https_err));
            html_len = sizeof(https_err) - 1;
        }
        strcpy(b->status, "HTTPS not supported");
    } else if (strncmp(url, "http://", 7) == 0) {
        strcpy(b->status, "Loading...");
        gui_invalidate(b->win_id);

        browser_http_response_t resp;
        if (browser_http_get(url, &resp) != 0 || !resp.body) {
            strcpy(b->status, "Error: HTTP request failed");
            browser_http_free(&resp);
            gui_invalidate(b->win_id);
            return;
        }
        if (resp.status_code >= 400) {
            strcpy(b->status, "Error: HTTP ");
            char code_buf[8];
            int sc = resp.status_code, ci = 0;
            char tmp[8]; int ti = 0;
            if (sc == 0) { tmp[ti++] = '0'; }
            else { while (sc > 0) { tmp[ti++] = '0' + (sc % 10); sc /= 10; } }
            while (ti > 0) code_buf[ci++] = tmp[--ti];
            code_buf[ci] = '\0';
            strncpy(b->status + 13, code_buf, 8);
            browser_http_free(&resp);
            gui_invalidate(b->win_id);
            return;
        }
        html_data = resp.body;
        html_len = resp.body_len;
        resp.body = NULL;
        browser_http_free(&resp);
    } else {
        char full_url[URL_MAX];
        strncpy(full_url, "http://", URL_MAX - 1);
        int plen = 7;
        strncpy(full_url + plen, url, URL_MAX - plen - 1);
        full_url[URL_MAX - 1] = '\0';
        strncpy(b->url, full_url, URL_MAX - 1);
        addr_set(b, full_url);

        strcpy(b->status, "Loading...");
        gui_invalidate(b->win_id);

        browser_http_response_t resp;
        if (browser_http_get(full_url, &resp) != 0 || !resp.body) {
            strcpy(b->status, "Error: Could not connect");
            browser_http_free(&resp);
            gui_invalidate(b->win_id);
            return;
        }
        html_data = resp.body;
        html_len = resp.body_len;
        resp.body = NULL;
        browser_http_free(&resp);
    }

    b->doc = kmalloc(sizeof(dom_document_t));
    if (!b->doc) {
        kfree(html_data);
        strcpy(b->status, "Error: Out of memory");
        gui_invalidate(b->win_id);
        return;
    }

    serial_puts("[BROWSER] Parsing HTML...\n");
    int rc = html_parse(html_data, html_len, b->doc);
    kfree(html_data);

    if (rc != 0) {
        strcpy(b->status, "Error: HTML parse failed");
        gui_invalidate(b->win_id);
        return;
    }

    if (b->doc->title[0]) {
        char title[GUI_MAX_TITLE];
        strncpy(title, b->doc->title, GUI_MAX_TITLE - 12);
        strcat(title, " - Browser");
        gui_set_title(b->win_id, title);
    }

    b->layout = kmalloc(sizeof(layout_result_t));
    if (!b->layout) {
        strcpy(b->status, "Error: Out of memory for layout");
        gui_invalidate(b->win_id);
        return;
    }

    int content_w = b->viewport_w - SCROLL_W;
    if (content_w < 100) content_w = 100;

    serial_puts("[BROWSER] Computing layout...\n");
    layout_compute(b->doc, content_w, b->layout);

    strcpy(b->status, "Done");
    serial_puts("[BROWSER] Page loaded\n");

    gui_invalidate(b->win_id);
}

static void browser_paint(int win_id, int cx, int cy, int cw, int ch)
{
    browser_state_t *b = g_browser;
    if (!b || b->win_id != win_id) return;

    b->viewport_w = cw;
    b->viewport_h = ch - ADDR_BAR_H - STATUS_H;
    if (b->viewport_h < 20) b->viewport_h = 20;

    int ax = cx;
    int ay = cy;

    fb_fill_rect(ax, ay, cw, ADDR_BAR_H, ADDR_BAR_BG);
    fb_draw_rect(ax, ay, cw, ADDR_BAR_H,
                 b->addr_focused ? ADDR_BAR_FOCUS : ADDR_BAR_BORDER);

    uint32_t btn_fg = FB_RGB(180, 180, 180);
    fb_draw_string(ax + 6, ay + 6, "<", btn_fg, ADDR_BAR_BG);
    fb_draw_string(ax + 20, ay + 6, ">", btn_fg, ADDR_BAR_BG);

    int url_x = ax + 38;
    int url_w = cw - 44;
    fb_fill_rect(url_x, ay + 4, url_w, ADDR_BAR_H - 8, FB_RGB(35, 35, 35));
    fb_draw_rect(url_x, ay + 4, url_w, ADDR_BAR_H - 8, ADDR_BAR_BORDER);

    int max_chars = (url_w - 8) / 8;
    if (max_chars > 0) {
        char display[512];
        int slen = strlen(b->addr_buf);
        int start = 0;
        if (slen > max_chars) start = slen - max_chars;
        strncpy(display, &b->addr_buf[start], max_chars);
        display[max_chars] = '\0';
        fb_draw_string(url_x + 4, ay + 6, display, ADDR_BAR_FG, FB_RGB(35, 35, 35));

        /* Cursor */
        if (b->addr_focused) {
            int cursor_x = url_x + 4 + (b->addr_pos - start) * 8;
            if (cursor_x >= url_x + 4 && cursor_x < url_x + url_w - 4) {
                fb_fill_rect(cursor_x, ay + 5, 2, ADDR_BAR_H - 10, ADDR_BAR_FG);
            }
        }
    }

    int vy = ay + ADDR_BAR_H;
    int vw = cw - SCROLL_W;
    int vh = b->viewport_h;

    fb_fill_rect(ax, vy, vw, vh, PAGE_BG);

    if (b->layout) {
        for (int i = 0; i < b->layout->cmd_count; i++) {
            paint_cmd_t *cmd = &b->layout->cmds[i];

            int px = ax + cmd->x;
            int py = vy + cmd->y - b->scroll_y;

            if (py + cmd->h < vy || py > vy + vh) continue;

            switch (cmd->type) {
                case PAINT_FILL_RECT:
                    fb_fill_rect(px, py, cmd->w, cmd->h, cmd->color);
                    break;

                case PAINT_TEXT:
                    for (int j = 0; j < cmd->text_len && cmd->text[j]; j++) {
                        int char_x = px + j * 8;
                        int char_y = py;
                        if (char_x >= ax && char_x + 8 <= ax + vw &&
                            char_y >= vy && char_y + 16 <= vy + vh) {
                            if (cmd->bg_color != 0) {
                                fb_fill_rect(char_x, char_y, 8, 16, cmd->bg_color);
                            }
                            fb_draw_char(char_x, char_y, cmd->text[j], cmd->color, PAGE_BG);
                            if (cmd->font_weight == FONT_WEIGHT_BOLD) {
                                fb_draw_char(char_x + 1, char_y, cmd->text[j], cmd->color, PAGE_BG);
                            }
                        }
                    }
                    if (cmd->text_decoration == TEXT_DECOR_UNDERLINE) {
                        int uy = py + 15;
                        if (uy >= vy && uy < vy + vh) {
                            fb_draw_hline(px, uy, cmd->text_len * 8, cmd->color);
                        }
                    }
                    break;

                case PAINT_LINE:
                    if (cmd->h == 0) {
                        fb_draw_hline(px, py, cmd->w, cmd->color);
                    }
                    break;
            }
        }
    } else if (b->status[0] && b->status[0] != 'D') {
        fb_draw_string(ax + 16, vy + 32, b->status, FB_RGB(200, 50, 50), PAGE_BG);
    } else {
        fb_draw_string(ax + 16, vy + 32, "Enter a URL and press Enter", FB_RGB(150, 150, 150), PAGE_BG);
        fb_draw_string(ax + 16, vy + 52, "Example: file:///docs/index.html", FB_RGB(120, 120, 120), PAGE_BG);
    }

    int sb_x = ax + vw;
    fb_fill_rect(sb_x, vy, SCROLL_W, vh, SCROLL_BG);

    if (b->layout && b->layout->content_height > vh) {
        int total_h = b->layout->content_height;
        int thumb_h = (vh * vh) / total_h;
        if (thumb_h < 20) thumb_h = 20;
        int thumb_y = vy + (b->scroll_y * (vh - thumb_h)) / (total_h - vh);
        fb_fill_rect(sb_x + 2, thumb_y, SCROLL_W - 4, thumb_h, SCROLL_THUMB);
    }

    int sy = vy + vh;
    fb_fill_rect(ax, sy, cw, STATUS_H, STATUS_BG);

    const char *status_text = b->hover_link[0] ? b->hover_link : b->status;
    if (status_text[0]) {
        int max_status = (cw - 8) / 8;
        char sbuf[256];
        strncpy(sbuf, status_text, max_status < 255 ? max_status : 255);
        sbuf[max_status < 255 ? max_status : 255] = '\0';
        fb_draw_string(ax + 4, sy + 2, sbuf, STATUS_FG, STATUS_BG);
    }
}


static void browser_key(int win_id, key_event_t *ev)
{
    browser_state_t *b = g_browser;
    if (!b || b->win_id != win_id) return;
    if (!ev->pressed) return;

    char c = ev->ascii;

    if (ev->modifiers & KEY_MOD_ALT) {
        if (ev->scancode == 0x4B) { /* Alt+Left = back */
            browser_go_back(b);
            return;
        }
        if (ev->scancode == 0x4D) { /* Alt+Right = forward */
            browser_go_forward(b);
            return;
        }
    }

    if (b->addr_focused) {
        if (c == '\n') {
            b->addr_buf[b->addr_pos] = '\0';
            b->addr_focused = 0;
            history_push(b, b->addr_buf);
            browser_load_url(b, b->addr_buf);
            return;
        }
        if (c == '\x1B') {
            addr_set(b, b->url);
            b->addr_focused = 0;
            gui_invalidate(b->win_id);
            return;
        }
        if (c == '\b') {
            if (b->addr_pos > 0) {
                b->addr_pos--;
                b->addr_buf[b->addr_pos] = '\0';
                gui_invalidate(b->win_id);
            }
            return;
        }
        if (c >= 32 && c < 127) {
            if (b->addr_pos < ADDR_BUF_MAX - 1) {
                b->addr_buf[b->addr_pos++] = c;
                b->addr_buf[b->addr_pos] = '\0';
                gui_invalidate(b->win_id);
            }
            return;
        }
        return;
    }

    if (ev->scancode == 0x48) { /* Up arrow */
        b->scroll_y -= 32;
        if (b->scroll_y < 0) b->scroll_y = 0;
        gui_invalidate(b->win_id);
    } else if (ev->scancode == 0x50) { /* Down arrow */
        b->scroll_y += 32;
        int max_scroll = 0;
        if (b->layout) max_scroll = b->layout->content_height - b->viewport_h;
        if (max_scroll < 0) max_scroll = 0;
        if (b->scroll_y > max_scroll) b->scroll_y = max_scroll;
        gui_invalidate(b->win_id);
    } else if (ev->scancode == 0x49) { /* Page Up */
        b->scroll_y -= b->viewport_h;
        if (b->scroll_y < 0) b->scroll_y = 0;
        gui_invalidate(b->win_id);
    } else if (ev->scancode == 0x51) { /* Page Down */
        b->scroll_y += b->viewport_h;
        int max_scroll = 0;
        if (b->layout) max_scroll = b->layout->content_height - b->viewport_h;
        if (max_scroll < 0) max_scroll = 0;
        if (b->scroll_y > max_scroll) b->scroll_y = max_scroll;
        gui_invalidate(b->win_id);
    } else if (ev->scancode == 0x47) { /* Home */
        b->scroll_y = 0;
        gui_invalidate(b->win_id);
    } else if (ev->scancode == 0x4F) { /* End */
        if (b->layout) {
            b->scroll_y = b->layout->content_height - b->viewport_h;
            if (b->scroll_y < 0) b->scroll_y = 0;
        }
        gui_invalidate(b->win_id);
    } else if (c == 'l' || c == 'L') {
        /* Focus address bar (like Ctrl+L) */
        b->addr_focused = 1;
        addr_set(b, b->url);
        gui_invalidate(b->win_id);
    }
}

#define MOUSE_MOVE  0
#define MOUSE_DOWN  1
#define MOUSE_UP    2

static void browser_mouse(int win_id, int type, int x, int y, int btn)
{
    browser_state_t *b = g_browser;
    if (!b || b->win_id != win_id) return;

    if (y < ADDR_BAR_H) {
        if (type == MOUSE_DOWN && btn == 1) {
            if (x < 16) {
                browser_go_back(b);
                return;
            }
            if (x >= 16 && x < 34) {
                browser_go_forward(b);
                return;
            }
            b->addr_focused = 1;
            gui_invalidate(b->win_id);
        }
        return;
    }

    int vy_offset = y - ADDR_BAR_H;
    int doc_y = vy_offset + b->scroll_y;
    int doc_x = x;

    if (type == MOUSE_MOVE && b->layout) {
        b->hover_link[0] = '\0';
        for (int i = 0; i < b->layout->link_count; i++) {
            layout_link_t *link = &b->layout->links[i];
            if (doc_x >= link->x && doc_x < link->x + link->w &&
                doc_y >= link->y && doc_y < link->y + link->h) {
                strncpy(b->hover_link, link->href, 255);
                b->hover_link[255] = '\0';
                break;
            }
        }
        gui_invalidate(b->win_id);
        return;
    }

    if (type == MOUSE_DOWN && btn == 1 && b->layout) {
        if (b->addr_focused) {
            b->addr_focused = 0;
            gui_invalidate(b->win_id);
        }

        for (int i = 0; i < b->layout->link_count; i++) {
            layout_link_t *link = &b->layout->links[i];
            if (doc_x >= link->x && doc_x < link->x + link->w &&
                doc_y >= link->y && doc_y < link->y + link->h) {
                char resolved[URL_MAX];
                resolve_url(b->url, link->href, resolved, URL_MAX);
                history_push(b, resolved);
                browser_load_url(b, resolved);
                return;
            }
        }
    }

    if (type == MOUSE_DOWN && (btn == 4 || btn == 5)) {
        int delta = (btn == 4) ? -48 : 48;
        b->scroll_y += delta;
        if (b->scroll_y < 0) b->scroll_y = 0;
        if (b->layout) {
            int max_scroll = b->layout->content_height - b->viewport_h;
            if (max_scroll < 0) max_scroll = 0;
            if (b->scroll_y > max_scroll) b->scroll_y = max_scroll;
        }
        gui_invalidate(b->win_id);
    }
}

static void browser_destroy(int win_id)
{
    browser_state_t *b = g_browser;
    if (!b || b->win_id != win_id) return;

    if (b->doc) kfree(b->doc);
    if (b->layout) kfree(b->layout);
    kfree(b);
    g_browser = NULL;
}

static void browser_resize(int win_id, int new_w, int new_h)
{
    browser_state_t *b = g_browser;
    if (!b || b->win_id != win_id) return;
    (void)new_w; (void)new_h;

    if (b->doc && b->layout) {
        int content_w = gui_win_content_w(win_id) - SCROLL_W;
        if (content_w < 100) content_w = 100;
        layout_compute(b->doc, content_w, b->layout);
    }
    gui_invalidate(win_id);
}

int gui_browser_create(void)
{
    if (g_browser) {
        gui_focus_window(g_browser->win_id);
        return g_browser->win_id;
    }

    browser_state_t *b = kmalloc(sizeof(browser_state_t));
    if (!b) return -1;
    memset(b, 0, sizeof(browser_state_t));

    int sw = gui_screen_w;
    int sh = gui_screen_h;
    int ww = sw * 3 / 4;
    int wh = sh * 3 / 4;
    if (ww < 400) ww = 400;
    if (wh < 300) wh = 300;
    int wx = (sw - ww) / 2;
    int wy = (sh - wh) / 2 - 20;
    if (wy < 0) wy = 0;

    int id = gui_create_window("Browser", wx, wy, ww, wh,
                               WIN_FLAG_VISIBLE | WIN_FLAG_CLOSABLE | WIN_FLAG_RESIZABLE);
    if (id < 0) {
        kfree(b);
        return -1;
    }

    b->win_id = id;
    b->addr_focused = 1;
    b->viewport_w = gui_win_content_w(id);
    b->viewport_h = gui_win_content_h(id) - ADDR_BAR_H - STATUS_H;
    strcpy(b->status, "Ready");

    gui_window_t *win = gui_get_window(id);
    if (win) {
        win->userdata = b;
        win->on_resize = browser_resize;
    }

    gui_set_paint_callback(id, browser_paint);
    gui_set_key_callback(id, browser_key);
    gui_set_mouse_callback(id, browser_mouse);

    if (win) win->on_destroy = browser_destroy;

    g_browser = b;

    gui_invalidate(id);
    return id;
}

void browser_navigate(int win_id, const char *url)
{
    browser_state_t *b = g_browser;
    if (!b || b->win_id != win_id) return;
    history_push(b, url);
    browser_load_url(b, url);
}
