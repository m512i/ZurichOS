/* ZurichOS GUI - Text Editor (Notepad)
 * Gap-buffer based text editor with undo/redo, find, clipboard,
 * line numbers, status bar, menu bar, word wrap, and dev mode.
 */

#include <gui/gui.h>
#include <gui/gui_internal.h>
#include <fs/vfs.h>
#include <mm/heap.h>
#include <string.h>


#define ED_BG           FB_RGB(30, 30, 30)
#define ED_FG           FB_RGB(220, 220, 220)
#define ED_GUTTER_BG    FB_RGB(24, 24, 24)
#define ED_GUTTER_FG    FB_RGB(90, 90, 90)
#define ED_GUTTER_ACT   FB_RGB(180, 180, 180)
#define ED_CURSOR_FG    FB_RGB(255, 255, 255)
#define ED_SEL_BG       FB_RGB(45, 70, 100)
#define ED_SEL_FG       FB_RGB(255, 255, 255)
#define ED_MENU_BG      FB_RGB(38, 38, 38)
#define ED_MENU_FG      FB_RGB(210, 210, 210)
#define ED_MENU_HOVER   FB_RGB(50, 65, 85)
#define ED_MENU_BORDER  FB_RGB(60, 60, 60)
#define ED_STATUS_BG    FB_RGB(0, 122, 204)
#define ED_STATUS_FG    FB_RGB(255, 255, 255)
#define ED_TOOLBAR_BG   FB_RGB(38, 38, 38)
#define ED_TOOLBAR_FG   FB_RGB(200, 200, 200)
#define ED_ACCENT       FB_RGB(96, 200, 255)
#define ED_FIND_BG      FB_RGB(22, 22, 22)
#define ED_FIND_BORDER  FB_RGB(80, 80, 80)
#define ED_MATCH_BG     FB_RGB(100, 80, 0)
#define ED_TAB_VIS      FB_RGB(60, 60, 60)
#define ED_NONPRINT     FB_RGB(80, 60, 60)
#define ED_DIVIDER      FB_RGB(50, 50, 50)
#define ED_DIALOG_BG    FB_RGB(42, 42, 42)
#define ED_DIALOG_BORDER FB_RGB(80, 80, 80)
#define ED_DEV_BG       FB_RGB(25, 25, 25)
#define ED_DEV_FG       FB_RGB(130, 130, 130)


#define ED_MENU_H       20
#define ED_STATUS_H     18
#define ED_GUTTER_W     40
#define ED_CHAR_W       8
#define ED_CHAR_H       16
#define ED_TAB_W        4


#define ED_INIT_SIZE    4096
#define ED_MAX_SIZE     (512 * 1024)
#define ED_GROW_SIZE    4096


#define UNDO_INSERT     0
#define UNDO_DELETE     1
#define UNDO_MAX        128

typedef struct {
    int type;
    int pos;
    char ch;
} undo_entry_t;


#define MENU_NONE_ED    0
#define MENU_FILE       1
#define MENU_EDIT       2

#define MFILE_NEW       0
#define MFILE_OPEN      1
#define MFILE_SAVE      2
#define MFILE_SAVEAS    3
#define MFILE_EXIT      4
#define MFILE_COUNT     5

#define MEDIT_UNDO      0
#define MEDIT_REDO      1
#define MEDIT_COPY      2
#define MEDIT_CUT       3
#define MEDIT_PASTE     4
#define MEDIT_SELALL    5
#define MEDIT_FIND      6
#define MEDIT_COUNT     7


#define DLG_NONE        0
#define DLG_OPEN        1
#define DLG_SAVEAS      2
#define DLG_FIND        3
#define DLG_CONFIRM_CLOSE 4


typedef struct {
    int win_id;
    
    char *buf;
    int buf_size;
    int gap_start;
    int gap_end;
    
    int cursor;
    
    int sel_start;
    int sel_end;
    int sel_active;
    
    int scroll_y;
    int scroll_x;
    
    char filepath[256];
    int modified;
    int readonly;
    
    undo_entry_t undo_stack[UNDO_MAX];
    int undo_top;
    undo_entry_t redo_stack[UNDO_MAX];
    int redo_top;
    
    int menu_open;
    int menu_hover;
    
    int dialog;
    char dialog_buf[256];
    int dialog_cursor;
    
    int find_active;
    char find_buf[128];
    int find_cursor;
    int find_match_pos;
    
    int show_line_numbers;
    int word_wrap;
    int show_nonprint;
    int tab_width;
    int show_devmode;
    
    int dev_read_bytes;
    int dev_write_bytes;
    int dev_syscalls;
    
    char *clipboard;
    int clip_len;
} editor_t;


static void ed_paint(int win_id, int cx, int cy, int cw, int ch);
static void ed_key(int win_id, key_event_t *ev);
static void ed_mouse(int win_id, int type, int mx, int my, int btn);
static void ed_destroy(int win_id);


static int ed_text_len(editor_t *ed)
{
    return ed->buf_size - (ed->gap_end - ed->gap_start);
}

static char ed_char_at(editor_t *ed, int pos)
{
    if (pos < 0 || pos >= ed_text_len(ed)) return '\0';
    if (pos < ed->gap_start) return ed->buf[pos];
    return ed->buf[ed->gap_end + (pos - ed->gap_start)];
}

static void ed_move_gap(editor_t *ed, int pos)
{
    if (pos < 0) pos = 0;
    int tlen = ed_text_len(ed);
    if (pos > tlen) pos = tlen;

    if (pos < ed->gap_start) {
        int n = ed->gap_start - pos;
        memmove(ed->buf + ed->gap_end - n, ed->buf + pos, n);
        ed->gap_start -= n;
        ed->gap_end -= n;
    } else if (pos > ed->gap_start) {
        int n = pos - ed->gap_start;
        memmove(ed->buf + ed->gap_start, ed->buf + ed->gap_end, n);
        ed->gap_start += n;
        ed->gap_end += n;
    }
}

static int ed_grow(editor_t *ed)
{
    if (ed->buf_size >= ED_MAX_SIZE) return -1;
    int new_size = ed->buf_size + ED_GROW_SIZE;
    if (new_size > ED_MAX_SIZE) new_size = ED_MAX_SIZE;
    char *nb = (char *)kmalloc(new_size);
    if (!nb) return -1;

    
    memcpy(nb, ed->buf, ed->gap_start);
    
    int post_len = ed->buf_size - ed->gap_end;
    memcpy(nb + new_size - post_len, ed->buf + ed->gap_end, post_len);
    ed->gap_end = new_size - post_len;
    kfree(ed->buf);
    ed->buf = nb;
    ed->buf_size = new_size;
    return 0;
}

static void ed_insert_char(editor_t *ed, char c)
{
    if (ed->gap_start == ed->gap_end) {
        if (ed_grow(ed) != 0) return;
    }
    ed_move_gap(ed, ed->cursor);
    ed->buf[ed->gap_start++] = c;
    ed->cursor++;
    ed->modified = 1;
}

static void ed_delete_char(editor_t *ed, int pos)
{
    if (pos < 0 || pos >= ed_text_len(ed)) return;
    ed_move_gap(ed, pos);
    ed->gap_end++;
    ed->modified = 1;
}

static void ed_delete_selection(editor_t *ed)
{
    if (!ed->sel_active) return;
    int s = ed->sel_start, e = ed->sel_end;
    if (s > e) { int t = s; s = e; e = t; }
    ed_move_gap(ed, s);
    ed->gap_end += (e - s);
    ed->cursor = s;
    ed->sel_active = 0;
    ed->modified = 1;
}


static void ed_undo_push(editor_t *ed, int type, int pos, char ch)
{
    if (ed->undo_top < UNDO_MAX) {
        undo_entry_t *u = &ed->undo_stack[ed->undo_top++];
        u->type = type;
        u->pos = pos;
        u->ch = ch;
    }
    ed->redo_top = 0;
}

static void ed_undo(editor_t *ed)
{
    if (ed->undo_top == 0) return;
    undo_entry_t *u = &ed->undo_stack[--ed->undo_top];
    if (u->type == UNDO_INSERT) {
        
        ed_delete_char(ed, u->pos);
        ed->cursor = u->pos;
    } else {
        
        ed_move_gap(ed, u->pos);
        if (ed->gap_start == ed->gap_end) ed_grow(ed);
        if (ed->gap_start < ed->gap_end) {
            ed->buf[ed->gap_start++] = u->ch;
        }
        ed->cursor = u->pos + 1;
    }
    if (ed->redo_top < UNDO_MAX) {
        ed->redo_stack[ed->redo_top++] = *u;
    }
    ed->modified = 1;
}

static void ed_redo(editor_t *ed)
{
    if (ed->redo_top == 0) return;
    undo_entry_t *u = &ed->redo_stack[--ed->redo_top];
    if (u->type == UNDO_INSERT) {
        ed_move_gap(ed, u->pos);
        if (ed->gap_start == ed->gap_end) ed_grow(ed);
        if (ed->gap_start < ed->gap_end) {
            ed->buf[ed->gap_start++] = u->ch;
        }
        ed->cursor = u->pos + 1;
    } else {
        ed_delete_char(ed, u->pos);
        ed->cursor = u->pos;
    }
    if (ed->undo_top < UNDO_MAX) {
        ed->undo_stack[ed->undo_top++] = *u;
    }
    ed->modified = 1;
}


static int ed_line_start(editor_t *ed, int pos)
{
    while (pos > 0 && ed_char_at(ed, pos - 1) != '\n') pos--;
    return pos;
}

static int ed_line_end(editor_t *ed, int pos)
{
    int len = ed_text_len(ed);
    while (pos < len && ed_char_at(ed, pos) != '\n') pos++;
    return pos;
}

static int ed_count_lines(editor_t *ed)
{
    int n = 1, len = ed_text_len(ed);
    for (int i = 0; i < len; i++)
        if (ed_char_at(ed, i) == '\n') n++;
    return n;
}

static int ed_cursor_line(editor_t *ed)
{
    int n = 0;
    for (int i = 0; i < ed->cursor; i++)
        if (ed_char_at(ed, i) == '\n') n++;
    return n;
}

static int ed_cursor_col(editor_t *ed)
{
    int ls = ed_line_start(ed, ed->cursor);
    return ed->cursor - ls;
}

static int ed_line_to_pos(editor_t *ed, int line)
{
    int n = 0, len = ed_text_len(ed);
    for (int i = 0; i < len; i++) {
        if (n == line) return i;
        if (ed_char_at(ed, i) == '\n') n++;
    }
    if (n == line) return len;
    return len;
}


static void ed_clear(editor_t *ed)
{
    ed->gap_start = 0;
    ed->gap_end = ed->buf_size;
    ed->cursor = 0;
    ed->scroll_y = 0;
    ed->scroll_x = 0;
    ed->sel_active = 0;
    ed->modified = 0;
    ed->undo_top = 0;
    ed->redo_top = 0;
}

static int ed_load_file(editor_t *ed, const char *path)
{
    vfs_node_t *node = vfs_lookup(path);
    if (!node) return -1;

    ed_clear(ed);
    strncpy(ed->filepath, path, 255);
    ed->filepath[255] = '\0';

    if (node->length == 0) return 0;

    
    while ((int)node->length > ed->buf_size - 64) {
        if (ed_grow(ed) != 0) return -1;
        ed->gap_end = ed->buf_size;
    }

    
    uint32_t off = 0;
    while (off < node->length) {
        uint32_t chunk = node->length - off;
        if (chunk > 4096) chunk = 4096;
        int rd = vfs_read(node, off, chunk, (uint8_t *)(ed->buf + ed->gap_start));
        if (rd <= 0) break;
        ed->gap_start += rd;
        off += rd;
        ed->dev_read_bytes += rd;
        ed->dev_syscalls++;
    }
    ed->cursor = 0;
    ed->modified = 0;

    
    gui_window_t *w = gui_get_window(ed->win_id);
    if (w) {
        char title[GUI_MAX_TITLE];
        
        const char *fname = path + strlen(path);
        while (fname > path && *(fname-1) != '/') fname--;
        strcpy(title, "Notepad - ");
        strcat(title, fname);
        gui_set_title(ed->win_id, title);
    }
    return 0;
}

static int ed_save_file(editor_t *ed, const char *path)
{
    if (!path || !path[0]) return -1;

    
    char dir_path[256], fname[64];
    strcpy(dir_path, path);
    char *last_slash = dir_path;
    for (char *p = dir_path; *p; p++)
        if (*p == '/') last_slash = p;
    if (last_slash == dir_path) {
        strcpy(fname, dir_path + 1);
        dir_path[1] = '\0';
    } else {
        strcpy(fname, last_slash + 1);
        *last_slash = '\0';
    }

    vfs_node_t *dir = vfs_lookup(dir_path);
    if (!dir) return -1;

    
    vfs_node_t *node = vfs_finddir(dir, fname);
    if (!node) {
        vfs_create(dir, fname, VFS_FILE);
        node = vfs_finddir(dir, fname);
        if (!node) return -1;
    }

    
    vfs_truncate(node);

    
    int tlen = ed_text_len(ed);
    uint32_t off = 0;
    
    if (ed->gap_start > 0) {
        int wr = vfs_write(node, off, ed->gap_start, (uint8_t *)ed->buf);
        if (wr > 0) { off += wr; ed->dev_write_bytes += wr; }
        ed->dev_syscalls++;
    }
    
    int post_len = tlen - ed->gap_start;
    if (post_len > 0) {
        int wr = vfs_write(node, off, post_len, (uint8_t *)(ed->buf + ed->gap_end));
        if (wr > 0) ed->dev_write_bytes += wr;
        ed->dev_syscalls++;
    }

    strncpy(ed->filepath, path, 255);
    ed->filepath[255] = '\0';
    ed->modified = 0;

    gui_window_t *w = gui_get_window(ed->win_id);
    if (w) {
        char title[GUI_MAX_TITLE];
        const char *fn = path + strlen(path);
        while (fn > path && *(fn-1) != '/') fn--;
        strcpy(title, "Notepad - ");
        strcat(title, fn);
        gui_set_title(ed->win_id, title);
    }
    return 0;
}


static void ed_copy(editor_t *ed)
{
    if (!ed->sel_active) return;
    int s = ed->sel_start, e = ed->sel_end;
    if (s > e) { int t = s; s = e; e = t; }
    int len = e - s;
    if (len <= 0) return;
    if (ed->clipboard) kfree(ed->clipboard);
    ed->clipboard = (char *)kmalloc(len + 1);
    if (!ed->clipboard) return;
    for (int i = 0; i < len; i++)
        ed->clipboard[i] = ed_char_at(ed, s + i);
    ed->clipboard[len] = '\0';
    ed->clip_len = len;
}

static void ed_cut(editor_t *ed)
{
    ed_copy(ed);
    ed_delete_selection(ed);
}

static void ed_paste(editor_t *ed)
{
    if (!ed->clipboard || ed->clip_len == 0) return;
    if (ed->sel_active) ed_delete_selection(ed);
    for (int i = 0; i < ed->clip_len; i++) {
        ed_undo_push(ed, UNDO_INSERT, ed->cursor, ed->clipboard[i]);
        ed_insert_char(ed, ed->clipboard[i]);
    }
}

static void ed_select_all(editor_t *ed)
{
    ed->sel_start = 0;
    ed->sel_end = ed_text_len(ed);
    ed->sel_active = 1;
}


static void ed_find_next(editor_t *ed)
{
    if (!ed->find_buf[0]) return;
    int flen = strlen(ed->find_buf);
    int tlen = ed_text_len(ed);
    int start = ed->cursor;
    for (int i = start; i <= tlen - flen; i++) {
        int match = 1;
        for (int j = 0; j < flen; j++) {
            char a = ed_char_at(ed, i + j);
            char b = ed->find_buf[j];
            if (a >= 'A' && a <= 'Z') a += 32;
            if (b >= 'A' && b <= 'Z') b += 32;
            if (a != b) { match = 0; break; }
        }
        if (match) {
            ed->cursor = i;
            ed->sel_start = i;
            ed->sel_end = i + flen;
            ed->sel_active = 1;
            ed->find_match_pos = i;
            return;
        }
    }
    
    for (int i = 0; i < start && i <= tlen - flen; i++) {
        int match = 1;
        for (int j = 0; j < flen; j++) {
            char a = ed_char_at(ed, i + j);
            char b = ed->find_buf[j];
            if (a >= 'A' && a <= 'Z') a += 32;
            if (b >= 'A' && b <= 'Z') b += 32;
            if (a != b) { match = 0; break; }
        }
        if (match) {
            ed->cursor = i;
            ed->sel_start = i;
            ed->sel_end = i + flen;
            ed->sel_active = 1;
            ed->find_match_pos = i;
            return;
        }
    }
    ed->find_match_pos = -1;
}


static void ed_ensure_visible(editor_t *ed, int ch)
{
    int line = ed_cursor_line(ed);
    int col = ed_cursor_col(ed);
    int text_h = ch - ED_MENU_H - ED_STATUS_H;
    int vis_lines = text_h / ED_CHAR_H;
    if (vis_lines < 1) vis_lines = 1;

    if (line < ed->scroll_y) ed->scroll_y = line;
    if (line >= ed->scroll_y + vis_lines) ed->scroll_y = line - vis_lines + 1;
    if (ed->scroll_y < 0) ed->scroll_y = 0;

    int gutter = ed->show_line_numbers ? ED_GUTTER_W : 0;
    (void)gutter;
    if (col < ed->scroll_x) ed->scroll_x = col;
    if (col >= ed->scroll_x + 60) ed->scroll_x = col - 59;
    if (ed->scroll_x < 0) ed->scroll_x = 0;
}


static void ed_itoa(int val, char *buf)
{
    if (val == 0) { buf[0] = '0'; buf[1] = '\0'; return; }
    int neg = 0;
    if (val < 0) { neg = 1; val = -val; }
    char tmp[12]; int i = 0;
    while (val > 0) { tmp[i++] = '0' + (val % 10); val /= 10; }
    int j = 0;
    if (neg) buf[j++] = '-';
    while (i > 0) buf[j++] = tmp[--i];
    buf[j] = '\0';
}


static void ed_paint(int win_id, int cx, int cy, int cw, int ch)
{
    gui_window_t *w = gui_get_window(win_id);
    if (!w || !w->userdata) return;
    editor_t *ed = (editor_t *)w->userdata;

    int y = cy;
    int gutter = ed->show_line_numbers ? ED_GUTTER_W : 0;
    int text_x = cx + gutter;
    int text_w = cw - gutter;
    int text_y = cy + ED_MENU_H;
    int text_h = ch - ED_MENU_H - ED_STATUS_H;
    int vis_lines = text_h / ED_CHAR_H;
    if (vis_lines < 1) vis_lines = 1;
    int vis_cols = text_w / ED_CHAR_W;
    if (vis_cols < 1) vis_cols = 1;

    
    fb_fill_rect(cx, y, cw, ED_MENU_H, ED_MENU_BG);
    fb_draw_hline(cx, y + ED_MENU_H - 1, cw, ED_DIVIDER);
    {
        int mx = cx + 4;
        uint32_t fbg = (ed->menu_open == MENU_FILE) ? ED_MENU_HOVER : ED_MENU_BG;
        fb_fill_rect(mx, y, 40, ED_MENU_H - 1, fbg);
        fb_draw_string(mx + 4, y + 3, "File", ED_MENU_FG, fbg);
        mx += 44;
        uint32_t ebg = (ed->menu_open == MENU_EDIT) ? ED_MENU_HOVER : ED_MENU_BG;
        fb_fill_rect(mx, y, 40, ED_MENU_H - 1, ebg);
        fb_draw_string(mx + 4, y + 3, "Edit", ED_MENU_FG, ebg);
        mx += 44;
        
        int rx = cx + cw - 4;
        rx -= 24;
        uint32_t dbg = ed->show_devmode ? ED_ACCENT : ED_MENU_BG;
        fb_draw_string(rx, y + 3, "Dv", ed->show_devmode ? ED_BG : ED_DEV_FG, dbg);
        rx -= 24;
        fb_draw_string(rx, y + 3, ed->show_nonprint ? "NP" : "  ",
                       ed->show_nonprint ? ED_ACCENT : ED_DEV_FG, ED_MENU_BG);
        rx -= 24;
        fb_draw_string(rx, y + 3, ed->word_wrap ? "Wr" : "  ",
                       ed->word_wrap ? ED_ACCENT : ED_DEV_FG, ED_MENU_BG);
        rx -= 24;
        fb_draw_string(rx, y + 3, ed->show_line_numbers ? "Ln" : "  ",
                       ed->show_line_numbers ? ED_ACCENT : ED_DEV_FG, ED_MENU_BG);
    }
    y += ED_MENU_H;

    
    if (gutter > 0)
        fb_fill_rect(cx, text_y, gutter, text_h, ED_GUTTER_BG);
    fb_fill_rect(text_x, text_y, text_w, text_h, ED_BG);

    int cur_line = ed_cursor_line(ed);
    int tlen = ed_text_len(ed);

    
    int line_num = 0;
    int pos = 0;
    
    while (line_num < ed->scroll_y && pos < tlen) {
        if (ed_char_at(ed, pos) == '\n') line_num++;
        pos++;
    }

    
    int ss = ed->sel_start, se = ed->sel_end;
    if (ss > se) { int t = ss; ss = se; se = t; }

    for (int vl = 0; vl < vis_lines; vl++) {
        int draw_line = ed->scroll_y + vl;
        int py = text_y + vl * ED_CHAR_H;

        
        if (gutter > 0) {
            char lnbuf[8];
            ed_itoa(draw_line + 1, lnbuf);
            uint32_t lnfg = (draw_line == cur_line) ? ED_GUTTER_ACT : ED_GUTTER_FG;
            int lnx = cx + gutter - fb_text_width(lnbuf) - 4;
            fb_draw_string(lnx, py, lnbuf, lnfg, ED_GUTTER_BG);
        }

        if (pos > tlen) break;

        
        int col = 0;
        while (pos <= tlen) {
            char c = (pos < tlen) ? ed_char_at(ed, pos) : '\0';
            if (c == '\n' || pos == tlen) {
                pos++;
                break;
            }

            int draw_col = col - ed->scroll_x;
            if (draw_col >= 0 && draw_col < vis_cols) {
                int px = text_x + draw_col * ED_CHAR_W;
                uint32_t bg = ED_BG;
                uint32_t fg = ED_FG;

                
                if (ed->sel_active && pos >= ss && pos < se) {
                    bg = ED_SEL_BG;
                    fg = ED_SEL_FG;
                }

                
                if (c == '\t') {
                    if (ed->show_nonprint) {
                        fb_draw_char(px, py, '>', ED_TAB_VIS, bg);
                    } else {
                        fb_draw_char(px, py, ' ', fg, bg);
                    }
                } else if (c < 0x20) {
                    if (ed->show_nonprint) {
                        fb_draw_char(px, py, '.', ED_NONPRINT, bg);
                    } else {
                        fb_draw_char(px, py, ' ', fg, bg);
                    }
                } else {
                    fb_draw_char(px, py, c, fg, bg);
                }
            }

            col++;
            if (c == '\t') col += (ed->tab_width - 1) - ((col - 1) % ed->tab_width);
            pos++;
        }
    }

    
    {
        int cl = ed_cursor_line(ed);
        int cc = ed_cursor_col(ed);
        int vy = cl - ed->scroll_y;
        int vx = cc - ed->scroll_x;
        if (vy >= 0 && vy < vis_lines && vx >= 0 && vx < vis_cols) {
            int cpx = text_x + vx * ED_CHAR_W;
            int cpy = text_y + vy * ED_CHAR_H;
            fb_fill_rect(cpx, cpy, 2, ED_CHAR_H, ED_CURSOR_FG);
        }
    }

    
    {
        int sy = cy + ch - ED_STATUS_H;
        fb_fill_rect(cx, sy, cw, ED_STATUS_H, ED_STATUS_BG);
        char sbuf[128] = "";
        char tmp[16];
        strcat(sbuf, "Ln ");
        ed_itoa(ed_cursor_line(ed) + 1, tmp); strcat(sbuf, tmp);
        strcat(sbuf, ", Col ");
        ed_itoa(ed_cursor_col(ed) + 1, tmp); strcat(sbuf, tmp);
        if (ed->modified) strcat(sbuf, "  *modified");
        strcat(sbuf, "  | ");
        if (ed->filepath[0])
            strcat(sbuf, ed->filepath);
        else
            strcat(sbuf, "untitled");
        fb_draw_string(cx + 8, sy + 2, sbuf, ED_STATUS_FG, ED_STATUS_BG);

        
        if (ed->show_devmode) {
            char db[80] = "buf:";
            ed_itoa(ed->buf_size, tmp); strcat(db, tmp);
            strcat(db, " len:"); ed_itoa(ed_text_len(ed), tmp); strcat(db, tmp);
            strcat(db, " gap:"); ed_itoa(ed->gap_end - ed->gap_start, tmp); strcat(db, tmp);
            strcat(db, " rd:"); ed_itoa(ed->dev_read_bytes, tmp); strcat(db, tmp);
            strcat(db, " wr:"); ed_itoa(ed->dev_write_bytes, tmp); strcat(db, tmp);
            int dx = cx + cw - fb_text_width(db) - 8;
            fb_draw_string(dx, sy + 2, db, FB_RGB(200,200,255), ED_STATUS_BG);
        }
    }

    
    if (ed->find_active) {
        int fy = cy + ch - ED_STATUS_H - 24;
        fb_fill_rect(cx, fy, cw, 24, ED_FIND_BG);
        fb_draw_rect(cx, fy, cw, 24, ED_FIND_BORDER);
        fb_draw_string(cx + 8, fy + 5, "Find:", ED_ACCENT, ED_FIND_BG);
        fb_fill_rect(cx + 52, fy + 3, 200, 18, FB_RGB(35,35,35));
        fb_draw_rect(cx + 52, fy + 3, 200, 18, ED_ACCENT);
        fb_draw_string(cx + 56, fy + 5, ed->find_buf, ED_FG, FB_RGB(35,35,35));
        fb_fill_rect(cx + 56 +
                     fb_text_width_n(ed->find_buf, ed->find_cursor),
                     fy + 4, 1, 14, ED_ACCENT);
        if (ed->find_match_pos >= 0) {
            fb_draw_string(cx + 260, fy + 5, "Found", FB_RGB(100,200,100), ED_FIND_BG);
        } else if (ed->find_buf[0]) {
            fb_draw_string(cx + 260, fy + 5, "Not found", FB_RGB(200,100,100), ED_FIND_BG);
        }
    }

    
    if (ed->menu_open == MENU_FILE) {
        static const char *fl[] = {"New      C-n","Open     C-o","Save     C-s","Save As     ","Exit        "};
        int mw = 136, mh = MFILE_COUNT * 20 + 4;
        int mx2 = cx + 4, my2 = cy + ED_MENU_H;
        fb_fill_rect(mx2+2, my2+2, mw, mh, FB_RGB(5,5,5));
        fb_fill_rect(mx2, my2, mw, mh, ED_MENU_BG);
        fb_draw_rect(mx2, my2, mw, mh, ED_MENU_BORDER);
        for (int i = 0; i < MFILE_COUNT; i++) {
            int iy = my2 + 2 + i * 20;
            uint32_t ibg = (i == ed->menu_hover) ? ED_MENU_HOVER : ED_MENU_BG;
            fb_fill_rect(mx2+1, iy, mw-2, 20, ibg);
            fb_draw_string(mx2+8, iy+3, fl[i], ED_MENU_FG, ibg);
        }
    }
    if (ed->menu_open == MENU_EDIT) {
        static const char *el[] = {"Undo     C-z","Redo     C-y","Copy     C-c","Cut      C-x",
                                    "Paste    C-v","Select All  ","Find     C-f"};
        int mw = 136, mh = MEDIT_COUNT * 20 + 4;
        int mx2 = cx + 48, my2 = cy + ED_MENU_H;
        fb_fill_rect(mx2+2, my2+2, mw, mh, FB_RGB(5,5,5));
        fb_fill_rect(mx2, my2, mw, mh, ED_MENU_BG);
        fb_draw_rect(mx2, my2, mw, mh, ED_MENU_BORDER);
        for (int i = 0; i < MEDIT_COUNT; i++) {
            int iy = my2 + 2 + i * 20;
            uint32_t ibg = (i == ed->menu_hover) ? ED_MENU_HOVER : ED_MENU_BG;
            fb_fill_rect(mx2+1, iy, mw-2, 20, ibg);
            fb_draw_string(mx2+8, iy+3, el[i], ED_MENU_FG, ibg);
        }
    }

    
    if (ed->dialog != DLG_NONE) {
        int dw = 300, dh = 80;
        int dx = cx + (cw-dw)/2, dy = cy + (ch-dh)/2;
        fb_fill_rect(dx+3, dy+3, dw, dh, FB_RGB(5,5,5));
        fb_fill_rect(dx, dy, dw, dh, ED_DIALOG_BG);
        fb_draw_rect(dx, dy, dw, dh, ED_DIALOG_BORDER);
        const char *title = "";
        switch (ed->dialog) {
        case DLG_OPEN:   title = "Open File"; break;
        case DLG_SAVEAS: title = "Save As"; break;
        case DLG_CONFIRM_CLOSE: title = "Unsaved Changes"; break;
        }
        fb_draw_string(dx+12, dy+8, title, ED_ACCENT, ED_DIALOG_BG);
        if (ed->dialog == DLG_CONFIRM_CLOSE) {
            fb_draw_string(dx+12, dy+28, "Save? Enter=Yes Esc=Discard", ED_MENU_FG, ED_DIALOG_BG);
        } else {
            fb_fill_rect(dx+12, dy+30, dw-24, 18, FB_RGB(22,22,22));
            fb_draw_rect(dx+12, dy+30, dw-24, 18, ED_ACCENT);
            fb_draw_string(dx+16, dy+33, ed->dialog_buf, ED_FG, FB_RGB(22,22,22));
            fb_fill_rect(dx+16 +
                         fb_text_width_n(ed->dialog_buf, ed->dialog_cursor),
                         dy+32, 1, 14, ED_ACCENT);
            fb_draw_string(dx+12, dy+56, "Enter=OK  Esc=Cancel", ED_DEV_FG, ED_DIALOG_BG);
        }
    }
}


static void ed_key(int win_id, key_event_t *ev)
{
    gui_window_t *w = gui_get_window(win_id);
    if (!w || !w->userdata) return;
    editor_t *ed = (editor_t *)w->userdata;
    int ch_val = gui_win_content_h(win_id);

    
    if (ed->dialog != DLG_NONE) {
        if (ev->ascii == 0x1B) { ed->dialog = DLG_NONE; gui_invalidate(win_id); return; }
        if (ed->dialog == DLG_CONFIRM_CLOSE) {
            if (ev->ascii == '\n') {
                ed_save_file(ed, ed->filepath);
                ed->dialog = DLG_NONE;
            }
            gui_invalidate(win_id); return;
        }
        if (ev->ascii == '\n') {
            if (ed->dialog == DLG_OPEN) {
                ed_load_file(ed, ed->dialog_buf);
            } else if (ed->dialog == DLG_SAVEAS) {
                ed_save_file(ed, ed->dialog_buf);
            }
            ed->dialog = DLG_NONE;
            gui_invalidate(win_id); return;
        }
        if (ev->ascii == '\b') {
            if (ed->dialog_cursor > 0) {
                ed->dialog_cursor--;
                int len = strlen(ed->dialog_buf);
                for (int i = ed->dialog_cursor; i < len; i++)
                    ed->dialog_buf[i] = ed->dialog_buf[i+1];
            }
            gui_invalidate(win_id); return;
        }
        if (ev->ascii >= 0x20 && ev->ascii < 0x7F && ed->dialog_cursor < 254) {
            int len = strlen(ed->dialog_buf);
            for (int i = len+1; i > ed->dialog_cursor; i--)
                ed->dialog_buf[i] = ed->dialog_buf[i-1];
            ed->dialog_buf[ed->dialog_cursor++] = ev->ascii;
            gui_invalidate(win_id); return;
        }
        return;
    }

    
    if (ed->find_active) {
        if (ev->ascii == 0x1B) { ed->find_active = 0; gui_invalidate(win_id); return; }
        if (ev->ascii == '\n') { ed_find_next(ed); gui_invalidate(win_id); return; }
        if (ev->ascii == '\b') {
            int len = strlen(ed->find_buf);
            if (len > 0) { ed->find_buf[len-1] = '\0'; ed->find_cursor--; }
            gui_invalidate(win_id); return;
        }
        if (ev->ascii >= 0x20 && ev->ascii < 0x7F && ed->find_cursor < 126) {
            int len = strlen(ed->find_buf);
            ed->find_buf[len] = ev->ascii;
            ed->find_buf[len+1] = '\0';
            ed->find_cursor++;
            gui_invalidate(win_id); return;
        }
        return;
    }

    
    if (ed->menu_open) {
        ed->menu_open = MENU_NONE_ED;
        gui_invalidate(win_id);
        if (ev->ascii == 0x1B) return;
    }

    
    if (ev->extended) {
        int shift = (ev->modifiers & KEY_MOD_SHIFT);
        switch (ev->scancode) {
        case 0x48: { 
            int cl = ed_cursor_line(ed);
            int cc = ed_cursor_col(ed);
            if (cl > 0) {
                int prev_start = ed_line_to_pos(ed, cl - 1);
                int prev_end = ed_line_end(ed, prev_start);
                int prev_len = prev_end - prev_start;
                ed->cursor = prev_start + (cc < prev_len ? cc : prev_len);
            }
            if (!shift) ed->sel_active = 0;
            else { if (!ed->sel_active) { ed->sel_active = 1; ed->sel_start = ed->cursor; } ed->sel_end = ed->cursor; }
            ed_ensure_visible(ed, ch_val);
            gui_invalidate(win_id); return;
        }
        case 0x50: { 
            int cl = ed_cursor_line(ed);
            int cc = ed_cursor_col(ed);
            int next_start = ed_line_to_pos(ed, cl + 1);
            if (next_start <= ed_text_len(ed)) {
                int next_end = ed_line_end(ed, next_start);
                int next_len = next_end - next_start;
                ed->cursor = next_start + (cc < next_len ? cc : next_len);
            }
            if (!shift) ed->sel_active = 0;
            else { if (!ed->sel_active) { ed->sel_active = 1; ed->sel_start = ed->cursor; } ed->sel_end = ed->cursor; }
            ed_ensure_visible(ed, ch_val);
            gui_invalidate(win_id); return;
        }
        case 0x4B: 
            if (ed->cursor > 0) ed->cursor--;
            if (!shift) ed->sel_active = 0;
            else { if (!ed->sel_active) { ed->sel_active = 1; ed->sel_start = ed->cursor + 1; } ed->sel_end = ed->cursor; }
            ed_ensure_visible(ed, ch_val);
            gui_invalidate(win_id); return;
        case 0x4D: 
            if (ed->cursor < ed_text_len(ed)) ed->cursor++;
            if (!shift) ed->sel_active = 0;
            else { if (!ed->sel_active) { ed->sel_active = 1; ed->sel_start = ed->cursor - 1; } ed->sel_end = ed->cursor; }
            ed_ensure_visible(ed, ch_val);
            gui_invalidate(win_id); return;
        case 0x47: 
            ed->cursor = ed_line_start(ed, ed->cursor);
            if (!shift) ed->sel_active = 0;
            ed_ensure_visible(ed, ch_val);
            gui_invalidate(win_id); return;
        case 0x4F: 
            ed->cursor = ed_line_end(ed, ed->cursor);
            if (!shift) ed->sel_active = 0;
            ed_ensure_visible(ed, ch_val);
            gui_invalidate(win_id); return;
        case 0x49: 
            { int vis = (ch_val - ED_MENU_H - ED_STATUS_H) / ED_CHAR_H;
              ed->scroll_y -= vis; if (ed->scroll_y < 0) ed->scroll_y = 0;
              int cl2 = ed_cursor_line(ed);
              if (cl2 > vis) { ed->cursor = ed_line_to_pos(ed, cl2 - vis); }
              else { ed->cursor = 0; }
            }
            if (!shift) ed->sel_active = 0;
            gui_invalidate(win_id); return;
        case 0x51: 
            { int vis = (ch_val - ED_MENU_H - ED_STATUS_H) / ED_CHAR_H;
              ed->scroll_y += vis;
              int cl2 = ed_cursor_line(ed);
              int total = ed_count_lines(ed);
              if (cl2 + vis < total) { ed->cursor = ed_line_to_pos(ed, cl2 + vis); }
              else { ed->cursor = ed_text_len(ed); }
            }
            if (!shift) ed->sel_active = 0;
            gui_invalidate(win_id); return;
        case 0x53: 
            if (ed->sel_active) { ed_delete_selection(ed); }
            else if (ed->cursor < ed_text_len(ed)) {
                char c = ed_char_at(ed, ed->cursor);
                ed_undo_push(ed, UNDO_DELETE, ed->cursor, c);
                ed_delete_char(ed, ed->cursor);
            }
            gui_invalidate(win_id); return;
        }
        return;
    }

    
    if (ev->modifiers & KEY_MOD_CTRL) {
        switch (ev->ascii) {
        case 'n': case 'N': ed_clear(ed); ed->filepath[0] = '\0';
            gui_set_title(win_id, "Notepad - untitled");
            gui_invalidate(win_id); return;
        case 'o': case 'O':
            ed->dialog = DLG_OPEN;
            strcpy(ed->dialog_buf, ed->filepath[0] ? ed->filepath : "/");
            ed->dialog_cursor = strlen(ed->dialog_buf);
            gui_invalidate(win_id); return;
        case 's': case 'S':
            if (ed->filepath[0]) { ed_save_file(ed, ed->filepath); }
            else {
                ed->dialog = DLG_SAVEAS;
                ed->dialog_buf[0] = '/'; ed->dialog_buf[1] = '\0';
                ed->dialog_cursor = 1;
            }
            gui_invalidate(win_id); return;
        case 'z': case 'Z': ed_undo(ed); ed_ensure_visible(ed, ch_val); gui_invalidate(win_id); return;
        case 'y': case 'Y': ed_redo(ed); ed_ensure_visible(ed, ch_val); gui_invalidate(win_id); return;
        case 'c': case 'C': ed_copy(ed); gui_invalidate(win_id); return;
        case 'x': case 'X': ed_cut(ed); gui_invalidate(win_id); return;
        case 'v': case 'V': ed_paste(ed); ed_ensure_visible(ed, ch_val); gui_invalidate(win_id); return;
        case 'a': case 'A': ed_select_all(ed); gui_invalidate(win_id); return;
        case 'f': case 'F':
            ed->find_active = !ed->find_active;
            if (ed->find_active) { ed->find_buf[0] = '\0'; ed->find_cursor = 0; ed->find_match_pos = -1; }
            gui_invalidate(win_id); return;
        }
    }

    
    if (ev->ascii == '\b') {
        if (ed->sel_active) { ed_delete_selection(ed); }
        else if (ed->cursor > 0) {
            ed->cursor--;
            char c = ed_char_at(ed, ed->cursor);
            ed_undo_push(ed, UNDO_DELETE, ed->cursor, c);
            ed_delete_char(ed, ed->cursor);
        }
        ed_ensure_visible(ed, ch_val);
        gui_invalidate(win_id); return;
    }

    
    if (ev->ascii == '\t') {
        if (ed->sel_active) ed_delete_selection(ed);
        ed_undo_push(ed, UNDO_INSERT, ed->cursor, '\t');
        ed_insert_char(ed, '\t');
        ed_ensure_visible(ed, ch_val);
        gui_invalidate(win_id); return;
    }

    
    if (ev->ascii == '\n') {
        if (ed->sel_active) ed_delete_selection(ed);
        ed_undo_push(ed, UNDO_INSERT, ed->cursor, '\n');
        ed_insert_char(ed, '\n');
        ed_ensure_visible(ed, ch_val);
        gui_invalidate(win_id); return;
    }

    
    if (ev->ascii == 0x1B) {
        ed->sel_active = 0;
        gui_invalidate(win_id); return;
    }

    
    if (ev->ascii >= 0x20 && ev->ascii < 0x7F) {
        if (ed->sel_active) ed_delete_selection(ed);
        ed_undo_push(ed, UNDO_INSERT, ed->cursor, ev->ascii);
        ed_insert_char(ed, ev->ascii);
        ed_ensure_visible(ed, ch_val);
        gui_invalidate(win_id);
    }
}


static void ed_mouse(int win_id, int type, int mx, int my, int btn)
{
    gui_window_t *w = gui_get_window(win_id);
    if (!w || !w->userdata) return;
    editor_t *ed = (editor_t *)w->userdata;
    int ch_val = gui_win_content_h(win_id);

    
    if (type == MOUSE_EVENT_SCROLL) {
        if (btn > 0) { ed->scroll_y -= 3; if (ed->scroll_y < 0) ed->scroll_y = 0; }
        else if (btn < 0) ed->scroll_y += 3;
        gui_invalidate(win_id); return;
    }

    
    if (type == MOUSE_EVENT_PRESS && btn == MOUSE_BUTTON_LEFT && my < ED_MENU_H) {
        if (mx >= 4 && mx < 44) {
            ed->menu_open = (ed->menu_open == MENU_FILE) ? MENU_NONE_ED : MENU_FILE;
            ed->menu_hover = -1;
        } else if (mx >= 48 && mx < 88) {
            ed->menu_open = (ed->menu_open == MENU_EDIT) ? MENU_NONE_ED : MENU_EDIT;
            ed->menu_hover = -1;
        } else {
            
            int cw2 = gui_win_content_w(win_id);
            int rx = cw2 - 4;
            if (mx >= rx-24 && mx < rx) { ed->show_devmode = !ed->show_devmode; }
            rx -= 24; if (mx >= rx-24 && mx < rx) { ed->show_nonprint = !ed->show_nonprint; }
            rx -= 24; if (mx >= rx-24 && mx < rx) { ed->word_wrap = !ed->word_wrap; }
            rx -= 24; if (mx >= rx-24 && mx < rx) { ed->show_line_numbers = !ed->show_line_numbers; }
            ed->menu_open = MENU_NONE_ED;
        }
        gui_invalidate(win_id); return;
    }

    
    if (ed->menu_open && type == MOUSE_EVENT_PRESS && btn == MOUSE_BUTTON_LEFT) {
        int my2 = my - ED_MENU_H;
        if (my2 >= 2) {
            int item = (my2 - 2) / 20;
            if (ed->menu_open == MENU_FILE && item >= 0 && item < MFILE_COUNT) {
                ed->menu_open = MENU_NONE_ED;
                switch (item) {
                case MFILE_NEW: ed_clear(ed); ed->filepath[0] = '\0';
                    gui_set_title(win_id, "Notepad - untitled"); break;
                case MFILE_OPEN:
                    ed->dialog = DLG_OPEN;
                    strcpy(ed->dialog_buf, ed->filepath[0] ? ed->filepath : "/");
                    ed->dialog_cursor = strlen(ed->dialog_buf); break;
                case MFILE_SAVE:
                    if (ed->filepath[0]) ed_save_file(ed, ed->filepath);
                    else { ed->dialog = DLG_SAVEAS; ed->dialog_buf[0]='/'; ed->dialog_buf[1]='\0'; ed->dialog_cursor=1; }
                    break;
                case MFILE_SAVEAS:
                    ed->dialog = DLG_SAVEAS;
                    strcpy(ed->dialog_buf, ed->filepath[0] ? ed->filepath : "/");
                    ed->dialog_cursor = strlen(ed->dialog_buf); break;
                case MFILE_EXIT:
                    if (ed->modified) { ed->dialog = DLG_CONFIRM_CLOSE; }
                    else gui_destroy_window(win_id);
                    break;
                }
                gui_invalidate(win_id); return;
            }
            if (ed->menu_open == MENU_EDIT && item >= 0 && item < MEDIT_COUNT) {
                ed->menu_open = MENU_NONE_ED;
                switch (item) {
                case MEDIT_UNDO: ed_undo(ed); break;
                case MEDIT_REDO: ed_redo(ed); break;
                case MEDIT_COPY: ed_copy(ed); break;
                case MEDIT_CUT: ed_cut(ed); break;
                case MEDIT_PASTE: ed_paste(ed); break;
                case MEDIT_SELALL: ed_select_all(ed); break;
                case MEDIT_FIND:
                    ed->find_active = 1; ed->find_buf[0]='\0'; ed->find_cursor=0; ed->find_match_pos=-1; break;
                }
                ed_ensure_visible(ed, ch_val);
                gui_invalidate(win_id); return;
            }
        }
        ed->menu_open = MENU_NONE_ED;
        gui_invalidate(win_id); return;
    }

    
    if (ed->menu_open && type == MOUSE_EVENT_MOVE) {
        int my2 = my - ED_MENU_H;
        ed->menu_hover = (my2 >= 2) ? (my2 - 2) / 20 : -1;
        gui_invalidate(win_id); return;
    }

    
    if (type == MOUSE_EVENT_PRESS && btn == MOUSE_BUTTON_LEFT && my >= ED_MENU_H) {
        int gutter = ed->show_line_numbers ? ED_GUTTER_W : 0;
        int text_mx = mx - gutter;
        int text_my = my - ED_MENU_H;
        int click_line = ed->scroll_y + text_my / ED_CHAR_H;
        int click_col = ed->scroll_x + text_mx / ED_CHAR_W;
        if (click_col < 0) click_col = 0;

        int pos = ed_line_to_pos(ed, click_line);
        int le = ed_line_end(ed, pos);
        int line_len = le - pos;
        if (click_col > line_len) click_col = line_len;
        ed->cursor = pos + click_col;
        ed->sel_active = 0;
        ed->menu_open = MENU_NONE_ED;
        gui_invalidate(win_id);
    }
}


static void ed_destroy(int win_id)
{
    gui_window_t *w = gui_get_window(win_id);
    if (w && w->userdata) {
        editor_t *ed = (editor_t *)w->userdata;
        if (ed->buf) kfree(ed->buf);
        if (ed->clipboard) kfree(ed->clipboard);
    }
}

int gui_editor_create(const char *path)
{
    int win_id = gui_create_window("Notepad - untitled", 100, 40, 520, 380,
                                    WIN_FLAG_CLOSABLE | WIN_FLAG_RESIZABLE);
    if (win_id < 0) return -1;

    editor_t *ed = (editor_t *)kmalloc(sizeof(editor_t));
    if (!ed) { gui_destroy_window(win_id); return -1; }
    memset(ed, 0, sizeof(editor_t));

    ed->win_id = win_id;
    ed->buf = (char *)kmalloc(ED_INIT_SIZE);
    if (!ed->buf) { kfree(ed); gui_destroy_window(win_id); return -1; }
    ed->buf_size = ED_INIT_SIZE;
    ed->gap_start = 0;
    ed->gap_end = ED_INIT_SIZE;
    ed->cursor = 0;
    ed->show_line_numbers = 1;
    ed->tab_width = ED_TAB_W;
    ed->find_match_pos = -1;
    ed->menu_hover = -1;

    gui_window_t *gw = gui_get_window(win_id);
    gw->userdata = ed;
    gui_set_paint_callback(win_id, ed_paint);
    gui_set_key_callback(win_id, ed_key);
    gui_set_mouse_callback(win_id, ed_mouse);
    gw->on_destroy = ed_destroy;

    if (path && path[0]) {
        ed_load_file(ed, path);
    }

    return win_id;
}
