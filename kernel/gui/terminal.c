/* ZurichOS GUI Terminal Emulator
 * Renders a shell inside a GUI window
 * Each terminal window gets its own independent terminal_t instance.
 */

#include <gui/gui.h>
#include <drivers/framebuffer.h>
#include <drivers/serial.h>
#include <drivers/wav.h>
#include <fs/vfs.h>
#include <shell/builtins.h>
#include <mm/heap.h>
#include <string.h>

#define TERM_COLS   80
#define TERM_ROWS   24
#define TERM_CHAR_W FB_FONT_WIDTH
#define TERM_CHAR_H FB_FONT_HEIGHT
#define MAX_TERMINALS 8
#define SCROLLBACK_LINES 500


typedef struct {
    char ch;
    uint32_t fg;
    uint32_t bg;
} term_cell_t;


#define ANSI_NORMAL  0
#define ANSI_ESC     1
#define ANSI_CSI     2


static const uint32_t ansi_colors[16] = {
    FB_RGB(32, 32, 32),     
    FB_RGB(210, 60, 60),    
    FB_RGB(80, 200, 120),   
    FB_RGB(230, 190, 50),   
    FB_RGB(100, 140, 230),  
    FB_RGB(200, 100, 220),  
    FB_RGB(100, 220, 220),  
    FB_RGB(200, 200, 200),  
    FB_RGB(80, 80, 80),     
    FB_RGB(240, 80, 80),    
    FB_RGB(120, 240, 160),  
    FB_RGB(255, 230, 80),   
    FB_RGB(140, 180, 255),  
    FB_RGB(240, 140, 255),  
    FB_RGB(148, 226, 213),  
    FB_RGB(240, 240, 240),  
};

typedef struct {
    int cols, rows;             
    term_cell_t *cells;         
    int cursor_x, cursor_y;
    uint32_t fg_color, bg_color;
    uint32_t default_fg, default_bg;
    int win_id;

    
    int ansi_state;
    int ansi_params[8];
    int ansi_param_count;

    
    char input_buf[256];
    int input_pos;
    int input_start_x, input_start_y;

    
    char history[8][256];
    int history_count;
    int history_write;
    int history_index;

    
    vfs_node_t *cwd;

    
    term_cell_t *scrollback;    
    int scroll_max;             
    int scroll_cols;            
    int scroll_lines;           
    int scroll_write;           
    int scroll_offset;          

    
    int sel_active;             
    int sel_start_x, sel_start_y; 
    int sel_end_x, sel_end_y;     
    int has_selection;           
} terminal_t;


#define CLIPBOARD_SIZE 4096
static char clipboard[CLIPBOARD_SIZE];
static int clipboard_len = 0;


#define TCELL(t, r, c) ((t)->cells[(r) * (t)->cols + (c)])
#define SCELL(t, line, c) ((t)->scrollback[(line) * (t)->scroll_cols + (c)])


static void sel_normalize(terminal_t *t, int *r0, int *c0, int *r1, int *c1)
{
    int sy = t->sel_start_y, sx = t->sel_start_x;
    int ey = t->sel_end_y,   ex = t->sel_end_x;
    if (sy > ey || (sy == ey && sx > ex)) {
        *r0 = ey; *c0 = ex; *r1 = sy; *c1 = sx;
    } else {
        *r0 = sy; *c0 = sx; *r1 = ey; *c1 = ex;
    }
}

static int cell_in_selection(terminal_t *t, int row, int col)
{
    if (!t->has_selection && !t->sel_active) return 0;
    int r0, c0, r1, c1;
    sel_normalize(t, &r0, &c0, &r1, &c1);
    if (row < r0 || row > r1) return 0;
    if (row == r0 && row == r1) return col >= c0 && col <= c1;
    if (row == r0) return col >= c0;
    if (row == r1) return col <= c1;
    return 1;
}

static void sel_copy_to_clipboard(terminal_t *t)
{
    int r0, c0, r1, c1;
    sel_normalize(t, &r0, &c0, &r1, &c1);
    clipboard_len = 0;

    for (int r = r0; r <= r1 && clipboard_len < CLIPBOARD_SIZE - 2; r++) {
        int start_c = (r == r0) ? c0 : 0;
        int end_c   = (r == r1) ? c1 : t->cols - 1;
        
        int last = start_c;
        for (int c = end_c; c >= start_c; c--) {
            if (r < t->rows && c < t->cols && TCELL(t, r, c).ch != ' ') {
                last = c;
                break;
            }
        }
        for (int c = start_c; c <= last && clipboard_len < CLIPBOARD_SIZE - 2; c++) {
            if (r < t->rows && c < t->cols) {
                char ch = TCELL(t, r, c).ch;
                clipboard[clipboard_len++] = (ch >= 32 && ch < 127) ? ch : ' ';
            }
        }
        if (r < r1 && clipboard_len < CLIPBOARD_SIZE - 2)
            clipboard[clipboard_len++] = '\n';
    }
    clipboard[clipboard_len] = '\0';
}


static terminal_t *active_term = NULL;



static void t_scroll(terminal_t *t)
{
    
    if (t->scrollback) {
        for (int x = 0; x < t->scroll_cols; x++) {
            SCELL(t, t->scroll_write, x) = (x < t->cols) ? TCELL(t, 0, x) :
                (term_cell_t){' ', t->fg_color, t->bg_color};
        }
        t->scroll_write = (t->scroll_write + 1) % t->scroll_max;
        if (t->scroll_lines < t->scroll_max) t->scroll_lines++;
    }

    
    for (int y = 0; y < t->rows - 1; y++) {
        for (int x = 0; x < t->cols; x++) {
            TCELL(t, y, x) = TCELL(t, y + 1, x);
        }
    }
    
    for (int x = 0; x < t->cols; x++) {
        TCELL(t, t->rows - 1, x).ch = ' ';
        TCELL(t, t->rows - 1, x).fg = t->fg_color;
        TCELL(t, t->rows - 1, x).bg = t->bg_color;
    }
}

static void t_emit_char(terminal_t *t, char c)
{
    if (c == '\n') {
        t->cursor_x = 0;
        t->cursor_y++;
        if (t->cursor_y >= t->rows) {
            t->cursor_y = t->rows - 1;
            t_scroll(t);
        }
        return;
    }
    if (c == '\r') {
        t->cursor_x = 0;
        return;
    }
    if (c == '\b') {
        if (t->cursor_x > 0) {
            t->cursor_x--;
            TCELL(t, t->cursor_y, t->cursor_x).ch = ' ';
        }
        return;
    }
    if (c == '\t') {
        int next = (t->cursor_x + 8) & ~7;
        if (next > t->cols) next = t->cols;
        while (t->cursor_x < next) {
            TCELL(t, t->cursor_y, t->cursor_x).ch = ' ';
            TCELL(t, t->cursor_y, t->cursor_x).fg = t->fg_color;
            TCELL(t, t->cursor_y, t->cursor_x).bg = t->bg_color;
            t->cursor_x++;
        }
        if (t->cursor_x >= t->cols) {
            t->cursor_x = 0;
            t->cursor_y++;
            if (t->cursor_y >= t->rows) {
                t->cursor_y = t->rows - 1;
                t_scroll(t);
            }
        }
        return;
    }

    if (c >= 32 && c < 127) {
        TCELL(t, t->cursor_y, t->cursor_x).ch = c;
        TCELL(t, t->cursor_y, t->cursor_x).fg = t->fg_color;
        TCELL(t, t->cursor_y, t->cursor_x).bg = t->bg_color;
        t->cursor_x++;
        if (t->cursor_x >= t->cols) {
            t->cursor_x = 0;
            t->cursor_y++;
            if (t->cursor_y >= t->rows) {
                t->cursor_y = t->rows - 1;
                t_scroll(t);
            }
        }
    }
}

static void t_ansi_apply_sgr(terminal_t *t)
{
    for (int i = 0; i < t->ansi_param_count; i++) {
        int p = t->ansi_params[i];
        if (p == 0) {
            t->fg_color = t->default_fg;
            t->bg_color = t->default_bg;
        } else if (p == 1) {
            for (int c = 0; c < 8; c++) {
                if (t->fg_color == ansi_colors[c]) {
                    t->fg_color = ansi_colors[c + 8];
                    break;
                }
            }
        } else if (p >= 30 && p <= 37) {
            t->fg_color = ansi_colors[p - 30];
        } else if (p == 39) {
            t->fg_color = t->default_fg;
        } else if (p >= 40 && p <= 47) {
            t->bg_color = ansi_colors[p - 40];
        } else if (p == 49) {
            t->bg_color = t->default_bg;
        } else if (p >= 90 && p <= 97) {
            t->fg_color = ansi_colors[p - 90 + 8];
        } else if (p >= 100 && p <= 107) {
            t->bg_color = ansi_colors[p - 100 + 8];
        }
    }
}

static void t_ansi_dispatch(terminal_t *t, char final)
{
    if (final == 'm') {
        if (t->ansi_param_count == 0) {
            t->ansi_params[0] = 0;
            t->ansi_param_count = 1;
        }
        t_ansi_apply_sgr(t);
    } else if (final == 'J') {
        int p = (t->ansi_param_count > 0) ? t->ansi_params[0] : 0;
        if (p == 2 || p == 3) {
            for (int r = 0; r < t->rows; r++)
                for (int c = 0; c < t->cols; c++) {
                    TCELL(t, r, c).ch = ' ';
                    TCELL(t, r, c).fg = t->fg_color;
                    TCELL(t, r, c).bg = t->bg_color;
                }
            t->cursor_x = 0;
            t->cursor_y = 0;
        }
    } else if (final == 'K') {
        for (int c = t->cursor_x; c < t->cols; c++) {
            TCELL(t, t->cursor_y, c).ch = ' ';
            TCELL(t, t->cursor_y, c).fg = t->fg_color;
            TCELL(t, t->cursor_y, c).bg = t->bg_color;
        }
    } else if (final == 'H' || final == 'f') {
        int row = (t->ansi_param_count > 0) ? t->ansi_params[0] : 1;
        int col = (t->ansi_param_count > 1) ? t->ansi_params[1] : 1;
        if (row < 1) row = 1;
        if (col < 1) col = 1;
        t->cursor_y = (row - 1 < t->rows) ? row - 1 : t->rows - 1;
        t->cursor_x = (col - 1 < t->cols) ? col - 1 : t->cols - 1;
    } else if (final == 'A') {
        int n = (t->ansi_param_count > 0 && t->ansi_params[0] > 0) ? t->ansi_params[0] : 1;
        t->cursor_y -= n;
        if (t->cursor_y < 0) t->cursor_y = 0;
    } else if (final == 'B') {
        int n = (t->ansi_param_count > 0 && t->ansi_params[0] > 0) ? t->ansi_params[0] : 1;
        t->cursor_y += n;
        if (t->cursor_y >= t->rows) t->cursor_y = t->rows - 1;
    } else if (final == 'C') {
        int n = (t->ansi_param_count > 0 && t->ansi_params[0] > 0) ? t->ansi_params[0] : 1;
        t->cursor_x += n;
        if (t->cursor_x >= t->cols) t->cursor_x = t->cols - 1;
    } else if (final == 'D') {
        int n = (t->ansi_param_count > 0 && t->ansi_params[0] > 0) ? t->ansi_params[0] : 1;
        t->cursor_x -= n;
        if (t->cursor_x < 0) t->cursor_x = 0;
    }
}

static void t_putchar(terminal_t *t, char c)
{
    switch (t->ansi_state) {
    case ANSI_NORMAL:
        if (c == '\033') {
            t->ansi_state = ANSI_ESC;
        } else {
            t_emit_char(t, c);
        }
        break;

    case ANSI_ESC:
        if (c == '[') {
            t->ansi_state = ANSI_CSI;
            t->ansi_param_count = 0;
            t->ansi_params[0] = 0;
        } else {
            t->ansi_state = ANSI_NORMAL;
            t_emit_char(t, c);
        }
        break;

    case ANSI_CSI:
        if (c >= '0' && c <= '9') {
            if (t->ansi_param_count == 0) t->ansi_param_count = 1;
            t->ansi_params[t->ansi_param_count - 1] =
                t->ansi_params[t->ansi_param_count - 1] * 10 + (c - '0');
        } else if (c == ';') {
            if (t->ansi_param_count < 8) {
                t->ansi_param_count++;
                t->ansi_params[t->ansi_param_count - 1] = 0;
            }
        } else if (c >= 0x40 && c <= 0x7E) {
            t_ansi_dispatch(t, c);
            t->ansi_state = ANSI_NORMAL;
        } else {
            t->ansi_state = ANSI_NORMAL;
        }
        break;
    }
}

static void t_puts(terminal_t *t, const char *str)
{
    while (*str) {
        t_putchar(t, *str++);
    }
}

static void t_print_prompt(terminal_t *t)
{
    extern char *shell_get_cwd_path(void);
    extern vfs_node_t *shell_get_cwd(void);
    extern void shell_set_cwd(vfs_node_t *dir);

    
    vfs_node_t *saved_cwd = shell_get_cwd();
    if (t->cwd) shell_set_cwd(t->cwd);

    t->fg_color = FB_TERM_GREEN;
    t_puts(t, "zurich");
    t->fg_color = t->default_fg;
    t_puts(t, ":");
    t->fg_color = FB_TERM_BLUE;
    char *cwd = shell_get_cwd_path();
    t_puts(t, cwd ? cwd : "/");
    t->fg_color = t->default_fg;
    t_puts(t, "> ");

    
    shell_set_cwd(saved_cwd);

    t->input_start_x = t->cursor_x;
    t->input_start_y = t->cursor_y;
    t->input_pos = 0;
    t->input_buf[0] = '\0';
}

static void t_history_add(terminal_t *t, const char *cmd)
{
    if (cmd[0] == '\0') return;
    strncpy(t->history[t->history_write], cmd, 255);
    t->history[t->history_write][255] = '\0';
    t->history_write = (t->history_write + 1) % 8;
    if (t->history_count < 8) t->history_count++;
}


void gui_term_putchar(char c)
{
    if (active_term) {
        t_putchar(active_term, c);
    }
}

void gui_term_set_color(uint32_t fg, uint32_t bg)
{
    if (active_term) {
        active_term->fg_color = fg;
        active_term->bg_color = bg;
        active_term->default_fg = fg;
        active_term->default_bg = bg;
    }
}

void gui_term_puts(const char *str)
{
    if (active_term) {
        t_puts(active_term, str);
    }
}

static void t_clear(terminal_t *t)
{
    for (int r = 0; r < t->rows; r++) {
        for (int c = 0; c < t->cols; c++) {
            TCELL(t, r, c).ch = ' ';
            TCELL(t, r, c).fg = t->fg_color;
            TCELL(t, r, c).bg = t->bg_color;
        }
    }
    t->cursor_x = 0;
    t->cursor_y = 0;
    t->scroll_offset = 0;
}


static void t_exec_command(terminal_t *t, const char *cmd)
{
    extern void vga_set_capture_callback(void (*putchar_fn)(char));
    extern void vga_clear_capture_callback(void);
    extern void fb_console_set_color_capture(void (*fn)(uint32_t, uint32_t));
    extern void fb_console_clear_color_capture(void);
    extern void shell_execute_line(char *line);
    extern vfs_node_t *shell_get_cwd(void);
    extern void shell_set_cwd(vfs_node_t *dir);

    if (strcmp(cmd, "clear") == 0) {
        t_clear(t);
        return;
    }

    
    vfs_node_t *saved_cwd = shell_get_cwd();
    if (t->cwd) shell_set_cwd(t->cwd);

    active_term = t;
    vga_set_capture_callback(gui_term_putchar);
    fb_console_set_capture(gui_term_putchar);
    fb_console_set_color_capture(gui_term_set_color);

    char cmd_copy[256];
    strncpy(cmd_copy, cmd, 255);
    cmd_copy[255] = '\0';

    shell_execute_line(cmd_copy);

    vga_clear_capture_callback();
    fb_console_clear_capture();
    fb_console_clear_color_capture();
    active_term = NULL;

    
    t->cwd = shell_get_cwd();
    shell_set_cwd(saved_cwd);
}


static void term_paint(int win_id, int cx, int cy, int cw, int ch)
{
    gui_window_t *w = gui_get_window(win_id);
    if (!w || !w->userdata) return;
    terminal_t *t = (terminal_t *)w->userdata;

    
    int vis_rows = t->rows;
    int vis_cols = t->cols;
    int area_rows = ch / TERM_CHAR_H;
    int area_cols = cw / TERM_CHAR_W;
    if (vis_rows > area_rows) vis_rows = area_rows;
    if (vis_cols > area_cols) vis_cols = area_cols;
    if (vis_rows < 0) vis_rows = 0;
    if (vis_cols < 0) vis_cols = 0;

    for (int r = 0; r < vis_rows; r++) {
        int logical = (int)t->scroll_lines - (int)t->scroll_offset + r;

        if (logical < 0) {
            
            for (int x = 0; x < vis_cols; x++)
                fb_draw_char(cx + x * TERM_CHAR_W, cy + r * TERM_CHAR_H,
                             ' ', t->default_fg, t->default_bg);
        } else if (logical < t->scroll_lines) {
            
            int idx = (t->scroll_write - t->scroll_lines + logical + t->scroll_max) % t->scroll_max;
            for (int x = 0; x < vis_cols; x++) {
                if (x < t->scroll_cols) {
                    term_cell_t *cell = &SCELL(t, idx, x);
                    char c = (cell->ch && cell->ch != '\0') ? cell->ch : ' ';
                    uint32_t fg = cell->fg ? cell->fg : t->default_fg;
                    uint32_t bg = cell->bg ? cell->bg : t->default_bg;
                    fb_draw_char(cx + x * TERM_CHAR_W, cy + r * TERM_CHAR_H,
                                 c, fg, bg);
                } else {
                    fb_draw_char(cx + x * TERM_CHAR_W, cy + r * TERM_CHAR_H,
                                 ' ', t->default_fg, t->default_bg);
                }
            }
        } else {
            
            int screen_row = logical - t->scroll_lines;
            if (screen_row >= 0 && screen_row < t->rows) {
                for (int x = 0; x < vis_cols; x++) {
                    term_cell_t *cell = &TCELL(t, screen_row, x);
                    char c = cell->ch ? cell->ch : ' ';
                    uint32_t fg = cell->fg;
                    uint32_t bg = cell->bg;
                    if (cell_in_selection(t, screen_row, x)) {
                        
                        fg = cell->bg;
                        bg = FB_RGB(80, 120, 200);
                    }
                    fb_draw_char(cx + x * TERM_CHAR_W, cy + r * TERM_CHAR_H,
                                 c, fg, bg);
                }
            }
        }
    }

    int grid_w = vis_cols * TERM_CHAR_W;
    int grid_h = vis_rows * TERM_CHAR_H;
    if (grid_w < cw)
        fb_fill_rect(cx + grid_w, cy, cw - grid_w, ch, t->default_bg);
    if (grid_h < ch)
        fb_fill_rect(cx, cy + grid_h, grid_w, ch - grid_h, t->default_bg);

    if (t->scroll_offset == 0) {
        int cur_px = cx + t->cursor_x * TERM_CHAR_W;
        int cur_py = cy + t->cursor_y * TERM_CHAR_H;
        fb_fill_rect(cur_px, cur_py + TERM_CHAR_H - 2, TERM_CHAR_W, 2, FB_TERM_CURSOR);
    } else {
        
        int si_x = cx + (t->cols - 8) * TERM_CHAR_W;
        if (si_x < cx) si_x = cx;
        fb_draw_string(si_x, cy,
                       "[SCROLL]", FB_TERM_YELLOW, GUI_COLOR_WINDOW_BG);
    }
}


#define SC_UP     0x48
#define SC_DOWN   0x50
#define SC_LEFT   0x4B
#define SC_RIGHT  0x4D
#define SC_PGUP   0x49
#define SC_PGDN   0x51
#define SC_HOME   0x47
#define SC_END    0x4F


static void t_erase_input_n(terminal_t *t, int len)
{
    t->cursor_x = t->input_start_x;
    t->cursor_y = t->input_start_y;

    int sx = t->input_start_x;
    int sy = t->input_start_y;
    for (int i = 0; i < len; i++) {
        TCELL(t, sy, sx).ch = ' ';
        TCELL(t, sy, sx).fg = t->default_fg;
        TCELL(t, sy, sx).bg = t->default_bg;
        sx++;
        if (sx >= t->cols) { sx = 0; sy++; if (sy >= t->rows) break; }
    }
}


static void t_redraw_input(terminal_t *t)
{
    t->cursor_x = t->input_start_x;
    t->cursor_y = t->input_start_y;
    t->fg_color = t->default_fg;
    t_puts(t, t->input_buf);
}


static void t_clear_input(terminal_t *t)
{
    t_erase_input_n(t, strlen(t->input_buf));
    t->input_pos = 0;
    t->input_buf[0] = '\0';
}


static void t_set_input(terminal_t *t, const char *str)
{
    int old_len = strlen(t->input_buf);
    strncpy(t->input_buf, str, 254);
    t->input_buf[254] = '\0';
    int new_len = strlen(t->input_buf);
    t_erase_input_n(t, old_len > new_len ? old_len : new_len);
    t->input_pos = new_len;
    t_redraw_input(t);
}


static void t_tab_complete(terminal_t *t)
{
    extern vfs_node_t *shell_get_cwd(void);
    extern void shell_set_cwd(vfs_node_t *dir);

    if (t->input_pos == 0) return;
    t->input_buf[t->input_pos] = '\0';

    
    char *word_start = t->input_buf;
    for (int i = t->input_pos - 1; i >= 0; i--) {
        if (t->input_buf[i] == ' ') {
            word_start = &t->input_buf[i + 1];
            break;
        }
    }

    int word_len = strlen(word_start);
    if (word_len == 0) return;

    int is_command = (word_start == t->input_buf);

    char *match = NULL;
    int match_count = 0;

    if (is_command) {
        for (int i = 0; shell_commands[i].name != NULL; i++) {
            if (strncmp(shell_commands[i].name, word_start, word_len) == 0) {
                if (match_count == 0) match = (char *)shell_commands[i].name;
                match_count++;
            }
        }
    } else {
        vfs_node_t *saved_cwd = shell_get_cwd();
        if (t->cwd) shell_set_cwd(t->cwd);

        vfs_node_t *cwd = shell_get_cwd();
        if (cwd) {
            uint32_t index = 0;
            dirent_t *entry;
            while ((entry = vfs_readdir(cwd, index++)) != NULL) {
                if (strncmp(entry->name, word_start, word_len) == 0) {
                    if (match_count == 0) match = entry->name;
                    match_count++;
                }
            }
        }

        shell_set_cwd(saved_cwd);
    }

    if (match_count == 1 && match) {
        int old_len = strlen(t->input_buf);
        strcpy(word_start, match);
        strcat(t->input_buf, " ");
        t->input_pos = strlen(t->input_buf);
        t_erase_input_n(t, old_len > t->input_pos ? old_len : t->input_pos);
        t_redraw_input(t);
    } else if (match_count > 1) {
        t_putchar(t, '\n');

        if (is_command) {
            for (int i = 0; shell_commands[i].name != NULL; i++) {
                if (strncmp(shell_commands[i].name, word_start, word_len) == 0) {
                    t_puts(t, shell_commands[i].name);
                    t_puts(t, "  ");
                }
            }
        } else {
            vfs_node_t *saved_cwd = shell_get_cwd();
            if (t->cwd) shell_set_cwd(t->cwd);

            vfs_node_t *cwd = shell_get_cwd();
            if (cwd) {
                uint32_t index = 0;
                dirent_t *entry;
                while ((entry = vfs_readdir(cwd, index++)) != NULL) {
                    if (strncmp(entry->name, word_start, word_len) == 0) {
                        t_puts(t, entry->name);
                        t_puts(t, "  ");
                    }
                }
            }

            shell_set_cwd(saved_cwd);
        }

        t_putchar(t, '\n');
        t_print_prompt(t);
        t_puts(t, t->input_buf);
    }
}


static void term_key(int win_id, key_event_t *ev)
{
    gui_window_t *w = gui_get_window(win_id);
    if (!w || !w->userdata) return;
    terminal_t *t = (terminal_t *)w->userdata;

    
    if (ev->extended) {
        int is_shift = (ev->modifiers & KEY_MOD_SHIFT) != 0;
        switch (ev->scancode) {
        case SC_UP:
            if (is_shift) {
                t->scroll_offset += 3;
                if (t->scroll_offset > t->scroll_lines)
                    t->scroll_offset = t->scroll_lines;
                gui_invalidate(t->win_id);
                return;
            }
            
            if (t->history_count > 0 && t->history_index > 0) {
                t->history_index--;
                int idx = (t->history_write - t->history_count + t->history_index + 8) % 8;
                t_set_input(t, t->history[idx]);
            }
            gui_invalidate(t->win_id);
            return;
        case SC_DOWN:
            if (is_shift) {
                if (t->scroll_offset > 3)
                    t->scroll_offset -= 3;
                else
                    t->scroll_offset = 0;
                gui_invalidate(t->win_id);
                return;
            }
            
            if (t->history_index < t->history_count - 1) {
                t->history_index++;
                int idx = (t->history_write - t->history_count + t->history_index + 8) % 8;
                t_set_input(t, t->history[idx]);
            } else if (t->history_index == t->history_count - 1) {
                t->history_index = t->history_count;
                t_clear_input(t);
            }
            gui_invalidate(t->win_id);
            return;
        case SC_PGUP:
            t->scroll_offset += t->rows - 1;
            if (t->scroll_offset > t->scroll_lines)
                t->scroll_offset = t->scroll_lines;
            gui_invalidate(t->win_id);
            return;
        case SC_PGDN:
            if (t->scroll_offset > t->rows - 1)
                t->scroll_offset -= t->rows - 1;
            else
                t->scroll_offset = 0;
            gui_invalidate(t->win_id);
            return;
        case SC_HOME:
            t->scroll_offset = t->scroll_lines;
            gui_invalidate(t->win_id);
            return;
        case SC_END:
            t->scroll_offset = 0;
            gui_invalidate(t->win_id);
            return;
        }
        return;
    }

    
    if (t->scroll_offset > 0) {
        t->scroll_offset = 0;
    }

    
    if (ev->modifiers & KEY_MOD_CTRL) {
        char base = ev->ascii;
        if (base >= 'a' && base <= 'z') base -= 32;

        switch (base) {
        case 'C':
            if (t->has_selection) {
                
                sel_copy_to_clipboard(t);
                t->has_selection = 0;
                gui_invalidate(t->win_id);
                return;
            }
            if (wav_is_playing()) wav_stop();
            t_puts(t, "^C\n");
            t->input_pos = 0;
            t->input_buf[0] = '\0';
            t->history_index = t->history_count;
            t_print_prompt(t);
            gui_invalidate(t->win_id);
            return;
        case 'V':
            
            if (clipboard_len > 0) {
                for (int i = 0; i < clipboard_len && t->input_pos < 254; i++) {
                    char pc = clipboard[i];
                    if (pc == '\n') continue; 
                    if (pc >= 32 && pc < 127) {
                        t->input_buf[t->input_pos++] = pc;
                        t_putchar(t, pc);
                    }
                }
                t->input_buf[t->input_pos] = '\0';
                gui_invalidate(t->win_id);
            }
            return;
        case 'P':
            if (wav_is_playing()) {
                if (wav_is_paused()) {
                    wav_resume();
                    t_puts(t, "[resumed]\n");
                } else {
                    wav_pause();
                    t_puts(t, "[paused]\n");
                }
                gui_invalidate(t->win_id);
            }
            return;
        case 'A':
            
            t->cursor_x = t->input_start_x;
            t->cursor_y = t->input_start_y;
            gui_invalidate(t->win_id);
            return;
        case 'E':
            
            t_erase_input_n(t, strlen(t->input_buf));
            t_redraw_input(t);
            gui_invalidate(t->win_id);
            return;
        case 'L':
            t_clear(t);
            t_print_prompt(t);
            t_puts(t, t->input_buf);
            gui_invalidate(t->win_id);
            return;
        case 'U':
            t_erase_input_n(t, strlen(t->input_buf));
            t->input_pos = 0;
            t->input_buf[0] = '\0';
            gui_invalidate(t->win_id);
            return;
        case 'W':
            
            if (t->input_pos > 0) {
                int old_pos = t->input_pos;
                while (t->input_pos > 0 && t->input_buf[t->input_pos - 1] == ' ')
                    t->input_pos--;
                while (t->input_pos > 0 && t->input_buf[t->input_pos - 1] != ' ')
                    t->input_pos--;
                
                int erase_len = strlen(t->input_buf);
                memmove(&t->input_buf[t->input_pos], &t->input_buf[old_pos],
                        strlen(&t->input_buf[old_pos]) + 1);
                
                t_erase_input_n(t, erase_len);
                t_redraw_input(t);
            }
            gui_invalidate(t->win_id);
            return;
        }
        return;
    }

    char c = ev->ascii;
    if (!c) return;

    if (c == '\n') {
        t_putchar(t, '\n');
        t->input_buf[t->input_pos] = '\0';

        if (t->input_pos > 0) {
            t_history_add(t, t->input_buf);
            t_exec_command(t, t->input_buf);
        }

        t->history_index = t->history_count;
        t_print_prompt(t);
        gui_invalidate(t->win_id);
    } else if (c == '\b' || c == 127) {
        if (t->input_pos > 0) {
            int old_len = t->input_pos;
            t->input_pos--;
            t->input_buf[t->input_pos] = '\0';
            
            t_erase_input_n(t, old_len);
            t_redraw_input(t);
            gui_invalidate(t->win_id);
        }
    } else if (c == '\t') {
        t_tab_complete(t);
        gui_invalidate(t->win_id);
    } else if (c >= 32 && c < 127) {
        if (t->input_pos < 254) {
            t->input_buf[t->input_pos++] = c;
            t->input_buf[t->input_pos] = '\0';
            t_putchar(t, c);
            gui_invalidate(t->win_id);
        }
    }
}


static void term_mouse(int win_id, int type, int mx, int my, int btn)
{
    gui_window_t *w = gui_get_window(win_id);
    if (!w || !w->userdata) return;
    terminal_t *t = (terminal_t *)w->userdata;

    
    int cell_x = mx / TERM_CHAR_W;
    int cell_y = my / TERM_CHAR_H;
    if (cell_x < 0) cell_x = 0;
    if (cell_x >= t->cols) cell_x = t->cols - 1;
    if (cell_y < 0) cell_y = 0;
    if (cell_y >= t->rows) cell_y = t->rows - 1;

    if (type == 1) { 
        
        t->sel_active = 1;
        t->has_selection = 0;
        t->sel_start_x = cell_x;
        t->sel_start_y = cell_y;
        t->sel_end_x = cell_x;
        t->sel_end_y = cell_y;
        gui_invalidate(t->win_id);
    }

    if (type == 3) { 
        if (t->sel_active) {
            t->sel_end_x = cell_x;
            t->sel_end_y = cell_y;
            t->has_selection = 1;
            gui_invalidate(t->win_id);
        }
    }

    if (type == 2) { 
        if (t->sel_active) {
            t->sel_end_x = cell_x;
            t->sel_end_y = cell_y;
            t->sel_active = 0;
            
            if (t->sel_start_x != t->sel_end_x || t->sel_start_y != t->sel_end_y) {
                t->has_selection = 1;
            } else {
                t->has_selection = 0;
            }
            gui_invalidate(t->win_id);
        }
    }

    if (type == 4) { 
        if (btn < 0) {
            t->scroll_offset += 3;
            if (t->scroll_offset > t->scroll_lines)
                t->scroll_offset = t->scroll_lines;
        } else if (btn > 0) {
            if (t->scroll_offset > 3)
                t->scroll_offset -= 3;
            else
                t->scroll_offset = 0;
        }
        gui_invalidate(t->win_id);
    }
}


static void term_destroy(int win_id)
{
    gui_window_t *w = gui_get_window(win_id);
    if (!w || !w->userdata) return;
    terminal_t *t = (terminal_t *)w->userdata;
    if (t->scrollback) {
        kfree(t->scrollback);
        t->scrollback = NULL;
    }
    if (t->cells) {
        kfree(t->cells);
        t->cells = NULL;
    }
}


static void term_resize(int win_id, int new_w, int new_h)
{
    gui_window_t *w = gui_get_window(win_id);
    if (!w || !w->userdata) return;
    terminal_t *t = (terminal_t *)w->userdata;

    int new_cols = (new_w - 2 * GUI_BORDER_WIDTH) / TERM_CHAR_W;
    int new_rows = (new_h - GUI_TITLEBAR_HEIGHT - GUI_BORDER_WIDTH) / TERM_CHAR_H;
    if (new_cols < 10) new_cols = 10;
    if (new_rows < 4) new_rows = 4;
    if (new_cols == t->cols && new_rows == t->rows) return;

    
    term_cell_t *new_cells = (term_cell_t *)kmalloc(new_rows * new_cols * sizeof(term_cell_t));
    if (!new_cells) return;

    
    for (int i = 0; i < new_rows * new_cols; i++) {
        new_cells[i].ch = ' ';
        new_cells[i].fg = t->default_fg;
        new_cells[i].bg = t->default_bg;
    }

    
    int copy_rows = (t->rows < new_rows) ? t->rows : new_rows;
    int copy_cols = (t->cols < new_cols) ? t->cols : new_cols;
    for (int r = 0; r < copy_rows; r++) {
        for (int c = 0; c < copy_cols; c++) {
            new_cells[r * new_cols + c] = TCELL(t, r, c);
        }
    }

    if (t->cells) kfree(t->cells);
    t->cells = new_cells;
    t->cols = new_cols;
    t->rows = new_rows;

    
    if (t->cursor_x >= t->cols) t->cursor_x = t->cols - 1;
    if (t->cursor_y >= t->rows) t->cursor_y = t->rows - 1;
    if (t->input_start_x >= t->cols) t->input_start_x = t->cols - 1;
    if (t->input_start_y >= t->rows) t->input_start_y = t->rows - 1;

    gui_invalidate(t->win_id);
}

int gui_terminal_create(int x, int y, int w, int h)
{
    terminal_t *t = (terminal_t *)kmalloc(sizeof(terminal_t));
    if (!t) return -1;
    memset(t, 0, sizeof(terminal_t));

    
    t->cols = TERM_COLS;
    t->rows = TERM_ROWS;

    
    t->cells = (term_cell_t *)kmalloc(t->rows * t->cols * sizeof(term_cell_t));
    if (!t->cells) { kfree(t); return -1; }

    
    t->scroll_max = SCROLLBACK_LINES;
    t->scroll_cols = t->cols;
    t->scrollback = (term_cell_t *)kmalloc(t->scroll_max * t->scroll_cols * sizeof(term_cell_t));
    if (!t->scrollback) { kfree(t->cells); kfree(t); return -1; }
    memset(t->scrollback, 0, t->scroll_max * t->scroll_cols * sizeof(term_cell_t));

    t->cursor_x = 0;
    t->cursor_y = 0;
    t->fg_color = FB_TERM_FG;
    t->bg_color = GUI_COLOR_WINDOW_BG;
    t->default_fg = FB_TERM_FG;
    t->default_bg = GUI_COLOR_WINDOW_BG;
    t->ansi_state = ANSI_NORMAL;
    t->ansi_param_count = 0;
    t->input_pos = 0;
    t->input_buf[0] = '\0';
    t->history_count = 0;
    t->history_write = 0;
    t->history_index = 0;

    
    t->cwd = vfs_get_root();

    for (int r = 0; r < t->rows; r++) {
        for (int c = 0; c < t->cols; c++) {
            TCELL(t, r, c).ch = ' ';
            TCELL(t, r, c).fg = FB_TERM_FG;
            TCELL(t, r, c).bg = GUI_COLOR_WINDOW_BG;
        }
    }

    int content_w = t->cols * TERM_CHAR_W;
    int content_h = t->rows * TERM_CHAR_H;
    int win_w = content_w + 2 * GUI_BORDER_WIDTH;
    int win_h = content_h + GUI_TITLEBAR_HEIGHT + GUI_BORDER_WIDTH;

    (void)w; (void)h;

    int win_id = gui_create_window("Terminal", x, y, win_w, win_h,
                                    WIN_FLAG_CLOSABLE | WIN_FLAG_RESIZABLE);
    if (win_id < 0) {
        kfree(t->scrollback);
        kfree(t->cells);
        kfree(t);
        return -1;
    }

    t->win_id = win_id;

    
    gui_window_t *win = gui_get_window(win_id);
    if (win) {
        win->userdata = t;
        win->on_destroy = term_destroy;
        win->on_resize = term_resize;
    }

    gui_set_paint_callback(win_id, term_paint);
    gui_set_key_callback(win_id, term_key);
    gui_set_mouse_callback(win_id, term_mouse);

    t->fg_color = FB_RGB(255, 255, 255);
    t_puts(t, "ZurichOS Terminal v0.1\n");
    t->fg_color = FB_TERM_FG;
    t_puts(t, "Type 'help' for available commands.\n\n");
    t_print_prompt(t);

    serial_puts("[GUI] Terminal created\n");
    return win_id;
}
