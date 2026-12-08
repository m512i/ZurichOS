/* ZurichOS Ring-3 Browser
 *
 * A deliberately small HTML reader that runs entirely in user mode.  It uses
 * the kernel only for the things a user app cannot own: fetching bytes over
 * the network (SYS_HTTP_GET) and rasterising text/rectangles into its window
 * surface (SYS_GUI_WIN_FILL / SYS_GUI_WIN_TEXT).  HTML parsing, layout,
 * scrolling, address-bar editing and link hit-testing live here in Ring 3.
 */

#include "../lib/libc/stdio.h"
#include "../lib/libc/string.h"
#include "../lib/libc/unistd.h"
#include "../lib/libc/fcntl.h"
#include "../lib/libc/syscall.h"

#define WIN_W        760
#define WIN_H        520
#define ADDR_H       28
#define STATUS_H     18
#define MARGIN       12
#define LINE_H       18
#define MAX_COLS     ((WIN_W - MARGIN * 2) / 8)
#define MAX_LINES    512
#define MAX_LINKS    64
#define HTML_MAX     65536

typedef struct {
    char text[128];
    unsigned char style;
    short link;
} render_line_t;

typedef struct {
    int x0, y0, x1, y1;
    char href[256];
} link_box_t;

static int win = -1;
static char html[HTML_MAX];
static char page_title[80];
static char current_url[512];
static char addr[512];
static int addr_len;
static int addr_focus;
static char status[128];

static render_line_t lines[MAX_LINES];
static int line_count;
static link_box_t links[MAX_LINKS];
static int link_count;
static int scroll_y;

static char cur_line[128];
static int cur_len;
static unsigned char cur_style;
static int cur_link;

static unsigned int col(unsigned r, unsigned g, unsigned b)
{
    return 0xFF000000u | (r << 16) | (g << 8) | b;
}

static void win_fill(int x, int y, int w, int h, unsigned color)
{
    if (w <= 0 || h <= 0) return;
    _syscall5(SYS_GUI_WIN_FILL, win,
              (x & 0xFFFF) | (y << 16),
              (w & 0xFFFF) | (h << 16),
              (int)color, 0);
}

static void win_text(int x, int y, const char *s, unsigned fg, unsigned bg)
{
    _syscall5(SYS_GUI_WIN_TEXT, win,
              (x & 0xFFFF) | (y << 16), (int)s, (int)fg, (int)bg);
}

static void append_str(char *dst, const char *src, int max)
{
    int dl = (int)strlen(dst);
    int sl = (int)strlen(src);
    if (dl >= max - 1) return;
    if (sl > max - 1 - dl) sl = max - 1 - dl;
    memcpy(dst + dl, src, (unsigned)sl);
    dst[dl + sl] = '\0';
}

static void set_status(const char *s)
{
    strncpy(status, s, sizeof(status) - 1);
    status[sizeof(status) - 1] = '\0';
}

static void flush_line(void)
{
    if (line_count >= MAX_LINES) { cur_len = 0; return; }
    render_line_t *ln = &lines[line_count++];
    int n = cur_len;
    if (n > (int)sizeof(ln->text) - 1) n = sizeof(ln->text) - 1;
    memcpy(ln->text, cur_line, (unsigned)n);
    ln->text[n] = '\0';
    ln->style = cur_style;
    ln->link = (short)cur_link;
    cur_len = 0;
}

static void blank_line(void)
{
    flush_line();
    if (line_count < MAX_LINES) {
        render_line_t *ln = &lines[line_count++];
        ln->text[0] = '\0';
        ln->style = 0;
        ln->link = -1;
    }
}

static void wrap_line(void)
{
    int sp = -1;
    for (int i = cur_len - 1; i >= 0; i--) {
        if (cur_line[i] == ' ') { sp = i; break; }
    }

    if (sp > 0) {
        char tail[128];
        int rem = cur_len - sp - 1;
        if (rem < 0) rem = 0;
        if (rem > (int)sizeof(tail) - 1) rem = sizeof(tail) - 1;
        memcpy(tail, cur_line + sp + 1, (unsigned)rem);
        tail[rem] = '\0';
        cur_len = sp;
        flush_line();
        memcpy(cur_line, tail, (unsigned)rem);
        cur_len = rem;
    } else {
        flush_line();
    }
}

static void emit_char(char c)
{
    if (c == '\r') return;
    if (c == '\n') { flush_line(); return; }
    if (c == '\t') {
        for (int i = 0; i < 4; i++) emit_char(' ');
        return;
    }
    if (cur_len >= MAX_COLS) wrap_line();
    if (cur_len < (int)sizeof(cur_line) - 1)
        cur_line[cur_len++] = c;
}

static void emit_text(const char *s, int len)
{
    for (int i = 0; i < len; i++) emit_char(s[i]);
}

static void emit_entity(const char *name, int len)
{
    if (len == 3 && strncmp(name, "amp", 3) == 0) emit_char('&');
    else if (len == 2 && strncmp(name, "lt", 2) == 0) emit_char('<');
    else if (len == 2 && strncmp(name, "gt", 2) == 0) emit_char('>');
    else if (len == 4 && strncmp(name, "quot", 4) == 0) emit_char('"');
    else if (len == 4 && strncmp(name, "apos", 4) == 0) emit_char('\'');
    else if (len == 4 && strncmp(name, "nbsp", 4) == 0) emit_char(' ');
    else if (len == 5 && strncmp(name, "mdash", 5) == 0) emit_char('-');
    else if (len == 5 && strncmp(name, "ndash", 5) == 0) emit_char('-');
    else if (len == 4 && strncmp(name, "copy", 4) == 0) emit_char('c');
    else emit_char('?');
}

static int add_link(const char *href)
{
    if (link_count >= MAX_LINKS) return -1;
    link_box_t *lb = &links[link_count];
    strncpy(lb->href, href, sizeof(lb->href) - 1);
    lb->href[sizeof(lb->href) - 1] = '\0';
    lb->x0 = lb->y0 = 0x7FFFFFFF;
    lb->x1 = lb->y1 = 0;
    return link_count++;
}

static int tag_is(const char *tag, int len, const char *name)
{
    if (len < 0) return 0;
    while (len > 0 && (tag[len - 1] == '/' || tag[len - 1] == ' ')) len--;
    int nlen = (int)strlen(name);
    if (len != nlen) return 0;
    for (int i = 0; i < len; i++) {
        char a = tag[i], b = name[i];
        if (a >= 'A' && a <= 'Z') a += 32;
        if (b >= 'A' && b <= 'Z') b += 32;
        if (a != b) return 0;
    }
    return 1;
}

static int find_attr(const char *tag, int len, const char *name,
                     char *out, int max)
{
    int nlen = (int)strlen(name);
    for (int i = 0; i + nlen < len; i++) {
        int ok = 1;
        for (int j = 0; j < nlen; j++) {
            char a = tag[i + j], b = name[j];
            if (a >= 'A' && a <= 'Z') a += 32;
            if (b >= 'A' && b <= 'Z') b += 32;
            if (a != b) { ok = 0; break; }
        }
        if (!ok) continue;

        int p = i + nlen;
        while (p < len && (tag[p] == ' ' || tag[p] == '\t')) p++;
        if (p >= len || tag[p] != '=') continue;
        p++;
        while (p < len && (tag[p] == ' ' || tag[p] == '\t')) p++;
        char quote = 0;
        if (p < len && (tag[p] == '"' || tag[p] == '\'')) quote = tag[p++];
        int o = 0;
        while (p < len && o < max - 1) {
            if (quote && tag[p] == quote) break;
            if (!quote && (tag[p] == ' ' || tag[p] == '>')) break;
            out[o++] = tag[p++];
        }
        out[o] = '\0';
        return o > 0;
    }
    return 0;
}

static void parse_html(const char *s, int len)
{
    line_count = 0;
    link_count = 0;
    cur_len = 0;
    cur_style = 0;
    cur_link = -1;
    page_title[0] = '\0';
    scroll_y = 0;

    int in_title = 0;
    int skip_until_close = 0;
    char skip_name[16];
    skip_name[0] = '\0';

    for (int i = 0; i < len; i++) {
        if (s[i] == '&') {
            int j = i + 1;
            while (j < len && j - i < 10 && s[j] != ';' && s[j] != '&') j++;
            if (j < len && s[j] == ';') {
                emit_entity(s + i + 1, j - i - 1);
                i = j;
                continue;
            }
        }

        if (s[i] != '<') {
            if (skip_until_close) continue;
            if (in_title) {
                int tl = (int)strlen(page_title);
                if (tl < (int)sizeof(page_title) - 1)
                    page_title[tl] = s[i];
                page_title[tl + 1] = '\0';
            } else {
                emit_char(s[i]);
            }
            continue;
        }

        if (i + 3 < len && s[i + 1] == '!' && s[i + 2] == '-' && s[i + 3] == '-') {
            i += 4;
            while (i + 2 < len && !(s[i] == '-' && s[i + 1] == '-' && s[i + 2] == '>')) i++;
            i += 2;
            continue;
        }

        int j = i + 1;
        int closing = 0;
        if (j < len && s[j] == '/') { closing = 1; j++; }
        int ts = j;
        while (j < len && s[j] != '>' && s[j] != ' ' && s[j] != '\t' && s[j] != '/') j++;
        int name_len = j - ts;
        while (j < len && s[j] != '>') j++;
        int tag_len = j - ts;
        if (name_len <= 0) { i = j; continue; }

        if (skip_until_close) {
            if (closing && tag_is(s + ts, name_len, skip_name))
                skip_until_close = 0;
            i = j;
            continue;
        }

        if (tag_is(s + ts, name_len, "title")) {
            in_title = !closing;
        } else if (tag_is(s + ts, name_len, "script") ||
                   tag_is(s + ts, name_len, "style")) {
            if (!closing) {
                skip_until_close = 1;
                strncpy(skip_name, s + ts, sizeof(skip_name) - 1);
                skip_name[sizeof(skip_name) - 1] = '\0';
            }
        } else if (tag_is(s + ts, name_len, "h1")) {
            if (!closing) { flush_line(); cur_style = 1; }
            else { blank_line(); cur_style = 0; }
        } else if (tag_is(s + ts, name_len, "h2")) {
            if (!closing) { flush_line(); cur_style = 2; }
            else { blank_line(); cur_style = 0; }
        } else if (tag_is(s + ts, name_len, "h3")) {
            if (!closing) { flush_line(); cur_style = 3; }
            else { blank_line(); cur_style = 0; }
        } else if (tag_is(s + ts, name_len, "p") ||
                   tag_is(s + ts, name_len, "div") ||
                   tag_is(s + ts, name_len, "tr")) {
            blank_line();
        } else if (tag_is(s + ts, name_len, "li")) {
            blank_line();
            if (!closing) {
                cur_style = 0;
                emit_text("- ", 2);
            }
        } else if (tag_is(s + ts, name_len, "br")) {
            flush_line();
        } else if (tag_is(s + ts, name_len, "hr")) {
            flush_line();
            if (line_count < MAX_LINES) {
                render_line_t *ln = &lines[line_count++];
                ln->text[0] = '\0';
                ln->style = 6;
                ln->link = -1;
            }
        } else if (tag_is(s + ts, name_len, "a")) {
            if (!closing) {
                char href[256];
                if (find_attr(s + ts, tag_len, "href", href, sizeof(href))) {
                    cur_link = add_link(href);
                    cur_style = 4;
                }
            } else {
                cur_link = -1;
                cur_style = 0;
            }
        } else if (tag_is(s + ts, name_len, "b") ||
                   tag_is(s + ts, name_len, "i") ||
                   tag_is(s + ts, name_len, "u") ||
                   tag_is(s + ts, name_len, "span") ||
                   tag_is(s + ts, name_len, "strong") ||
                   tag_is(s + ts, name_len, "em") ||
                   tag_is(s + ts, name_len, "code")) {
        } else if (tag_is(s + ts, name_len, "body") ||
                   tag_is(s + ts, name_len, "html") ||
                   tag_is(s + ts, name_len, "head") ||
                   tag_is(s + ts, name_len, "ul") ||
                   tag_is(s + ts, name_len, "ol") ||
                   tag_is(s + ts, name_len, "table") ||
                   tag_is(s + ts, name_len, "tbody")) {
            if (!closing && (tag_is(s + ts, name_len, "body") ||
                             tag_is(s + ts, name_len, "ul") ||
                             tag_is(s + ts, name_len, "ol")))
                flush_line();
        } else {
        }

        i = j;
    }

    flush_line();
}

static void resolve_url(const char *base, const char *href, char *out, int max)
{
    if (!href || !href[0]) {
        strncpy(out, base, max - 1); out[max - 1] = '\0';
        return;
    }
    if (strncmp(href, "http://", 7) == 0 ||
        strncmp(href, "https://", 8) == 0 ||
        strncmp(href, "file://", 7) == 0) {
        strncpy(out, href, max - 1); out[max - 1] = '\0';
        return;
    }

    if (href[0] == '/') {
        if (strncmp(base, "file://", 7) == 0) {
            strcpy(out, "file://");
            append_str(out, href, max);
        } else if (strncmp(base, "http://", 7) == 0) {
            int host_end = 7;
            while (base[host_end] && base[host_end] != '/') host_end++;
            strncpy(out, base, host_end);
            out[host_end] = '\0';
            append_str(out, href, max);
        } else {
            strncpy(out, href, max - 1); out[max - 1] = '\0';
        }
        return;
    }

    strncpy(out, base, max - 1); out[max - 1] = '\0';
    int slash = -1;
    for (int i = 0; out[i]; i++) if (out[i] == '/') slash = i;
    if (slash >= 0) out[slash + 1] = '\0';
    append_str(out, href, max);
}

static void load_url(const char *url);

static void render(void)
{
    _syscall1(SYS_GUI_WIN_BEGIN, win);
    win_fill(0, 0, WIN_W, WIN_H, col(255, 255, 255));

    win_fill(0, 0, WIN_W, ADDR_H, col(32, 35, 44));
    win_fill(6, 4, WIN_W - 12, ADDR_H - 8, col(24, 27, 34));

    int max_chars = (WIN_W - 24) / 8;
    int start = 0;
    if (addr_len > max_chars) start = addr_len - max_chars;
    char disp[96];
    int dn = addr_len - start;
    if (dn > (int)sizeof(disp) - 1) dn = sizeof(disp) - 1;
    if (dn > 0) memcpy(disp, addr + start, (unsigned)dn);
    disp[dn] = '\0';
    win_text(10, 6, disp, col(214, 217, 224), col(24, 27, 34));

    if (addr_focus) {
        int cx = 10 + (addr_len - start) * 8;
        if (cx < WIN_W - 10) win_fill(cx, 6, 2, 16, col(113, 181, 235));
    }

    int y0 = ADDR_H + 6;
    int visible = (WIN_H - y0 - STATUS_H) / LINE_H;
    int max_scroll = line_count - visible;
    if (max_scroll < 0) max_scroll = 0;
    if (scroll_y > max_scroll) scroll_y = max_scroll;
    if (scroll_y < 0) scroll_y = 0;

    for (int l = 0; l < link_count; l++) {
        links[l].x0 = links[l].y0 = 0x7FFFFFFF;
        links[l].x1 = links[l].y1 = 0;
    }

    int drawn = 0;
    for (int i = scroll_y; i < line_count && drawn < visible; i++, drawn++) {
        int y = y0 + drawn * LINE_H;
        render_line_t *ln = &lines[i];

        if (ln->style == 6) {
            win_fill(MARGIN, y + 8, WIN_W - MARGIN * 2, 1, col(200, 200, 200));
            continue;
        }

        unsigned fg = col(32, 32, 32);
        if (ln->style == 1) fg = col(16, 16, 16);
        else if (ln->style == 2) fg = col(24, 24, 24);
        else if (ln->style == 3) fg = col(40, 40, 40);
        else if (ln->style == 4) fg = col(24, 92, 180);

        win_text(MARGIN, y, ln->text, fg, col(255, 255, 255));

        if (ln->link >= 0 && ln->link < link_count && ln->text[0]) {
            int tw = (int)strlen(ln->text) * 8;
            win_fill(MARGIN, y + 15, tw, 1, col(24, 92, 180));
            link_box_t *lb = &links[ln->link];
            if (MARGIN < lb->x0) lb->x0 = MARGIN;
            if (y < lb->y0) lb->y0 = y;
            if (MARGIN + tw > lb->x1) lb->x1 = MARGIN + tw;
            if (y + 16 > lb->y1) lb->y1 = y + 16;
        }
    }

    if (line_count == 0) {
        win_text(MARGIN, y0, status[0] ? status : "Enter a URL and press Enter",
                 col(120, 120, 120), col(255, 255, 255));
        win_text(MARGIN, y0 + LINE_H, "Try: file:///docs/index.html",
                 col(150, 150, 150), col(255, 255, 255));
    }

    win_fill(0, WIN_H - STATUS_H, WIN_W, STATUS_H, col(32, 35, 44));
    win_text(6, WIN_H - STATUS_H + 1, status, col(160, 166, 180),
             col(32, 35, 44));
    _syscall1(SYS_GUI_WIN_END, win);
}

static void load_url(const char *url)
{
    strncpy(current_url, url, sizeof(current_url) - 1);
    current_url[sizeof(current_url) - 1] = '\0';
    strncpy(addr, url, sizeof(addr) - 1);
    addr[sizeof(addr) - 1] = '\0';
    addr_len = (int)strlen(addr);
    addr_focus = 0;
    scroll_y = 0;
    line_count = 0;
    link_count = 0;
    set_status("Loading...");
    render();
    _syscall0(SYS_GUI_WM_PUMP);

    int len = 0;

    if (strncmp(url, "file://", 7) == 0) {
        const char *path = url + 7;
        int fd = open(path, O_RDONLY);
        if (fd < 0) {
            set_status("File not found");
            render();
            return;
        }
        while (len < HTML_MAX - 1) {
            int n = read(fd, html + len, HTML_MAX - 1 - len);
            if (n <= 0) break;
            len += n;
        }
        close(fd);
    } else if (strncmp(url, "http://", 7) == 0) {
        int n = _syscall3(SYS_HTTP_GET, (int)url, (int)html, HTML_MAX - 1);
        if (n < 0) {
            set_status("HTTP request failed");
            render();
            return;
        }
        len = n;
    } else if (strncmp(url, "https://", 8) == 0) {
        set_status("HTTPS is not supported yet");
        render();
        return;
    } else {
        char full[512];
        strcpy(full, "http://");
        append_str(full, url, sizeof(full));
        load_url(full);
        return;
    }

    html[len] = '\0';
    parse_html(html, len);

    if (page_title[0])
        _syscall2(SYS_GUI_WIN_SET_TITLE, win, (int)page_title);

    set_status("Done");
    render();
    _syscall0(SYS_GUI_WM_PUMP);
}

static void handle_key(int *ev)
{
    int pressed = ev[1];
    int sc = ev[2];
    int ascii = ev[3];
    if (!pressed) return;

    if (addr_focus) {
        if (ascii == '\n') {
            addr[addr_len] = '\0';
            load_url(addr);
            return;
        }
        if (ascii == 0x1B) {
            addr_focus = 0;
            strncpy(addr, current_url, sizeof(addr) - 1);
            addr[sizeof(addr) - 1] = '\0';
            addr_len = (int)strlen(addr);
            render();
            return;
        }
        if (ascii == '\b') {
            if (addr_len > 0) {
                addr_len--;
                addr[addr_len] = '\0';
                render();
            }
            return;
        }
        if (ascii >= 32 && ascii < 127 && addr_len < (int)sizeof(addr) - 1) {
            addr[addr_len++] = (char)ascii;
            addr[addr_len] = '\0';
            render();
        }
        return;
    }

    if (ascii == 'l' || ascii == 'L') {
        addr_focus = 1;
        strncpy(addr, current_url, sizeof(addr) - 1);
        addr[sizeof(addr) - 1] = '\0';
        addr_len = (int)strlen(addr);
        render();
        return;
    }

    if (sc == 0x48) { scroll_y -= 1; render(); }          /* up */
    else if (sc == 0x50) { scroll_y += 1; render(); }     /* down */
    else if (sc == 0x49) { scroll_y -= 8; render(); }     /* page up */
    else if (sc == 0x51) { scroll_y += 8; render(); }     /* page down */
    else if (sc == 0x47) { scroll_y = 0; render(); }      /* home */
    else if (sc == 0x4F) { scroll_y = line_count; render(); } /* end */
}

static void handle_mouse(int *ev)
{
    int type = ev[1];
    int x = ev[2];
    int y = ev[3];
    int btn = ev[4];

    if (type == 4) { /* scroll */
        scroll_y -= btn * 2;
        if (scroll_y < 0) scroll_y = 0;
        render();
        return;
    }

    if (type != 1 || btn != 1) return; /* only left press */

    if (y < ADDR_H) {
        addr_focus = 1;
        render();
        return;
    }

    for (int i = 0; i < link_count; i++) {
        link_box_t *lb = &links[i];
        if (lb->x1 <= lb->x0 || lb->y1 <= lb->y0) continue;
        if (x >= lb->x0 && x < lb->x1 && y >= lb->y0 && y < lb->y1) {
            char resolved[512];
            resolve_url(current_url, lb->href, resolved, sizeof(resolved));
            load_url(resolved);
            return;
        }
    }
}

int main(void)
{
    int fbinfo[4];
    fbinfo[0] = 1024; fbinfo[1] = 768;
    _syscall1(SYS_GUI_GETINFO, (int)fbinfo);

    int x = (fbinfo[0] - WIN_W) / 2;
    int y = (fbinfo[1] - WIN_H) / 2;
    if (x < 0) x = 0;
    if (y < 0) y = 0;

    win = _syscall5(SYS_GUI_WIN_CREATE, (int)"Browser", x, y, WIN_W, WIN_H);
    if (win < 0) {
        printf("browser: window manager not available\n");
        return 1;
    }

    addr_focus = 0;
    set_status("Ready");
    load_url("file:///docs/index.html");

    for (;;) {
        int ev[5];
        int r;
        while ((r = _syscall2(SYS_GUI_WIN_EVENT, win, (int)ev)) > 0) {
            if (r == 1) handle_key(ev);
            else if (r == 2) handle_mouse(ev);
        }
        if (r < 0) break;

        _syscall0(SYS_GUI_WM_PUMP);
        _syscall1(SYS_SLEEP, 10);
    }

    _syscall1(SYS_GUI_WIN_CLOSE, win);
    return 0;
}
