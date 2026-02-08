/* ZurichOS GUI - File Manager
 * Browse VFS directories with icons, open/delete files
 */

#include <gui/gui.h>
#include <gui/gui_internal.h>
#include <fs/vfs.h>
#include <drivers/framebuffer.h>
#include <mm/heap.h>
#include <string.h>


#define FM_BG           GUI_COLOR_WINDOW_BG
#define FM_HEADER_BG    FB_RGB(35, 35, 52)
#define FM_PATH_FG      FB_RGB(148, 226, 213)
#define FM_PATH_BG      FM_HEADER_BG
#define FM_LABEL_FG     FB_RGB(210, 210, 230)
#define FM_SIZE_FG      FB_RGB(140, 140, 160)
#define FM_DIR_FG       FB_RGB(120, 180, 240)
#define FM_FILE_FG      FB_RGB(200, 200, 220)
#define FM_SEL_BG       FB_RGB(55, 60, 90)
#define FM_HOVER_BG     FB_RGB(42, 44, 60)
#define FM_DIVIDER      FB_RGB(50, 50, 70)
#define FM_BTN_BG       FB_RGB(50, 50, 75)
#define FM_BTN_FG       FB_RGB(200, 200, 220)
#define FM_BTN_HOVER    FB_RGB(70, 70, 100)
#define FM_ICON_DIR     FB_RGB(120, 180, 240)
#define FM_ICON_FILE    FB_RGB(160, 160, 180)
#define FM_ICON_EXE     FB_RGB(120, 220, 170)
#define FM_ICON_MUSIC   FB_RGB(220, 140, 180)
#define FM_ICON_IMG     FB_RGB(200, 160, 100)
#define FM_DEL_FG       FB_RGB(220, 80, 80)


#define FM_ROW_H        20
#define FM_TOOLBAR_H    28
#define FM_PATH_H       22
#define FM_HEADER_H     (FM_TOOLBAR_H + FM_PATH_H)
#define FM_ICON_W       12
#define FM_NAME_X       20
#define FM_SIZE_X_OFF   200   
#define FM_MAX_ENTRIES  128
#define FM_MAX_PATH     256

typedef struct {
    char name[VFS_MAX_NAME];
    uint32_t size;
    uint8_t is_dir;
} fm_entry_t;

typedef struct {
    int win_id;
    char path[FM_MAX_PATH];
    fm_entry_t entries[FM_MAX_ENTRIES];
    int entry_count;
    int selected;       
    int scroll_offset;  
    int hover_back;     
    int hover_up;       
    int hover_del;      
} fm_state_t;


static void fm_paint(int win_id, int cx, int cy, int cw, int ch);
static void fm_key(int win_id, key_event_t *ev);
static void fm_mouse(int win_id, int type, int mx, int my, int btn);
static void fm_destroy(int win_id);
static void fm_refresh(fm_state_t *fm);
static void fm_navigate(fm_state_t *fm, const char *name);

static void itoa_size(uint32_t val, char *buf)
{
    if (val < 1024) {
        
        int i = 0;
        char tmp[12];
        if (val == 0) { buf[0] = '0'; buf[1] = ' '; buf[2] = 'B'; buf[3] = '\0'; return; }
        while (val > 0) { tmp[i++] = '0' + (val % 10); val /= 10; }
        int j;
        for (j = 0; j < i; j++) buf[j] = tmp[i - 1 - j];
        buf[j++] = ' '; buf[j++] = 'B'; buf[j] = '\0';
    } else if (val < 1024 * 1024) {
        uint32_t kb = val / 1024;
        int i = 0;
        char tmp[12];
        while (kb > 0) { tmp[i++] = '0' + (kb % 10); kb /= 10; }
        int j;
        for (j = 0; j < i; j++) buf[j] = tmp[i - 1 - j];
        buf[j++] = ' '; buf[j++] = 'K'; buf[j++] = 'B'; buf[j] = '\0';
    } else {
        uint32_t mb = val / (1024 * 1024);
        uint32_t frac = (val % (1024 * 1024)) * 10 / (1024 * 1024);
        int i = 0;
        char tmp[12];
        if (mb == 0) { tmp[i++] = '0'; }
        else { while (mb > 0) { tmp[i++] = '0' + (mb % 10); mb /= 10; } }
        int j;
        for (j = 0; j < i; j++) buf[j] = tmp[i - 1 - j];
        buf[j++] = '.';
        buf[j++] = '0' + frac;
        buf[j++] = ' '; buf[j++] = 'M'; buf[j++] = 'B'; buf[j] = '\0';
    }
}

static int str_ends_with(const char *str, const char *suffix)
{
    int slen = strlen(str);
    int xlen = strlen(suffix);
    if (xlen > slen) return 0;
    for (int i = 0; i < xlen; i++) {
        char a = str[slen - xlen + i];
        char b = suffix[i];
        if (a >= 'a' && a <= 'z') a -= 32;
        if (b >= 'a' && b <= 'z') b -= 32;
        if (a != b) return 0;
    }
    return 1;
}

static uint32_t fm_icon_color(fm_entry_t *e)
{
    if (e->is_dir) return FM_ICON_DIR;
    if (str_ends_with(e->name, ".ELF") || str_ends_with(e->name, ".BIN"))
        return FM_ICON_EXE;
    if (str_ends_with(e->name, ".WAV") || str_ends_with(e->name, ".MP3"))
        return FM_ICON_MUSIC;
    if (str_ends_with(e->name, ".BMP") || str_ends_with(e->name, ".PNG"))
        return FM_ICON_IMG;
    return FM_ICON_FILE;
}

static char fm_icon_char(fm_entry_t *e)
{
    if (e->is_dir) return 'D';
    if (str_ends_with(e->name, ".ELF") || str_ends_with(e->name, ".BIN"))
        return 'X';
    if (str_ends_with(e->name, ".WAV") || str_ends_with(e->name, ".MP3"))
        return '~';
    if (str_ends_with(e->name, ".BMP") || str_ends_with(e->name, ".PNG"))
        return '#';
    return '-';
}

static void fm_refresh(fm_state_t *fm)
{
    fm->entry_count = 0;
    fm->selected = -1;
    fm->scroll_offset = 0;

    vfs_node_t *dir = vfs_lookup(fm->path);
    if (!dir) return;

    uint32_t idx = 0;
    dirent_t *de;
    while ((de = vfs_readdir(dir, idx)) != NULL && fm->entry_count < FM_MAX_ENTRIES) {
        
        if (strcmp(de->name, ".") == 0 || strcmp(de->name, "..") == 0) {
            idx++;
            continue;
        }
        fm_entry_t *e = &fm->entries[fm->entry_count];
        strncpy(e->name, de->name, VFS_MAX_NAME - 1);
        e->name[VFS_MAX_NAME - 1] = '\0';

        
        vfs_node_t *child = vfs_finddir(dir, de->name);
        if (child) {
            e->is_dir = (child->flags & VFS_DIRECTORY) ? 1 : 0;
            e->size = child->length;
        } else {
            e->is_dir = 0;
            e->size = 0;
        }
        fm->entry_count++;
        idx++;
    }

    
    for (int i = 0; i < fm->entry_count - 1; i++) {
        for (int j = i + 1; j < fm->entry_count; j++) {
            int swap = 0;
            if (fm->entries[i].is_dir < fm->entries[j].is_dir) {
                swap = 1;
            } else if (fm->entries[i].is_dir == fm->entries[j].is_dir) {
                
                const char *a = fm->entries[i].name;
                const char *b = fm->entries[j].name;
                while (*a && *b) {
                    char ca = *a, cb = *b;
                    if (ca >= 'a' && ca <= 'z') ca -= 32;
                    if (cb >= 'a' && cb <= 'z') cb -= 32;
                    if (ca != cb) break;
                    a++; b++;
                }
                char ca = *a, cb = *b;
                if (ca >= 'a' && ca <= 'z') ca -= 32;
                if (cb >= 'a' && cb <= 'z') cb -= 32;
                if (ca > cb) swap = 1;
            }
            if (swap) {
                fm_entry_t tmp = fm->entries[i];
                fm->entries[i] = fm->entries[j];
                fm->entries[j] = tmp;
            }
        }
    }
}

static void fm_navigate(fm_state_t *fm, const char *name)
{
    if (strcmp(name, "..") == 0) {
        
        int len = strlen(fm->path);
        if (len <= 1) return; 
        
        if (fm->path[len - 1] == '/' && len > 1) {
            fm->path[len - 1] = '\0';
            len--;
        }
        
        char *last = fm->path + len - 1;
        while (last > fm->path && *last != '/') last--;
        if (last == fm->path) {
            fm->path[1] = '\0'; 
        } else {
            *last = '\0';
        }
    } else {
        
        int len = strlen(fm->path);
        if (len > 1 && fm->path[len - 1] != '/') {
            strcat(fm->path, "/");
        }
        strcat(fm->path, name);
    }
    fm_refresh(fm);
}


static void fm_draw_icon(int x, int y, uint32_t color, char ch, uint32_t bg)
{
    fb_draw_char(x + 2, y + 2, ch, color, bg);
}

static void fm_paint(int win_id, int cx, int cy, int cw, int ch)
{
    gui_window_t *w = gui_get_window(win_id);
    if (!w || !w->userdata) return;
    fm_state_t *fm = (fm_state_t *)w->userdata;

    int y = cy;

    
    fb_fill_rect(cx, y, cw, FM_TOOLBAR_H, FM_HEADER_BG);

    
    uint32_t back_bg = fm->hover_back ? FM_BTN_HOVER : FM_BTN_BG;
    fb_fill_rect(cx + 4, y + 4, 40, 20, back_bg);
    fb_draw_rect(cx + 4, y + 4, 40, 20, FM_DIVIDER);
    fb_draw_string(cx + 10, y + 7, "<- Up", FM_BTN_FG, back_bg);

    
    uint32_t del_bg = fm->hover_del ? FM_BTN_HOVER : FM_BTN_BG;
    int del_x = cx + 52;
    fb_fill_rect(del_x, y + 4, 48, 20, del_bg);
    fb_draw_rect(del_x, y + 4, 48, 20, FM_DIVIDER);
    fb_draw_string(del_x + 6, y + 7, "Delete", fm->selected >= 0 ? FM_DEL_FG : FM_SIZE_FG, del_bg);

    
    char countbuf[32] = "";
    {
        int n = fm->entry_count;
        char tmp[12];
        int i = 0;
        if (n == 0) { tmp[i++] = '0'; }
        else { while (n > 0) { tmp[i++] = '0' + (n % 10); n /= 10; } }
        int j;
        for (j = 0; j < i; j++) countbuf[j] = tmp[i - 1 - j];
        countbuf[j] = '\0';
        strcat(countbuf, " items");
    }
    fb_draw_string(cx + cw - strlen(countbuf) * 8 - 8, y + 7, countbuf, FM_SIZE_FG, FM_HEADER_BG);

    y += FM_TOOLBAR_H;

    
    fb_fill_rect(cx, y, cw, FM_PATH_H, FM_HEADER_BG);
    fb_draw_hline(cx, y, cw, FM_DIVIDER);
    fb_draw_string(cx + 8, y + 4, fm->path, FM_PATH_FG, FM_PATH_BG);
    y += FM_PATH_H;

    
    fb_fill_rect(cx, y, cw, FM_ROW_H, FM_HEADER_BG);
    fb_draw_string(cx + FM_NAME_X, y + 3, "Name", FM_SIZE_FG, FM_HEADER_BG);
    int size_x = cx + cw - FM_SIZE_X_OFF;
    if (size_x < cx + 100) size_x = cx + 100;
    fb_draw_string(size_x, y + 3, "Size", FM_SIZE_FG, FM_HEADER_BG);
    y += FM_ROW_H;
    fb_draw_hline(cx, y, cw, FM_DIVIDER);

    
    int list_h = ch - FM_HEADER_H - FM_ROW_H;
    int visible_rows = list_h / FM_ROW_H;
    if (visible_rows < 1) visible_rows = 1;

    
    if (fm->scroll_offset > fm->entry_count - visible_rows)
        fm->scroll_offset = fm->entry_count - visible_rows;
    if (fm->scroll_offset < 0) fm->scroll_offset = 0;

    for (int i = 0; i < visible_rows; i++) {
        int idx = fm->scroll_offset + i;
        int ry = y + i * FM_ROW_H;

        if (ry + FM_ROW_H > cy + ch) break;

        if (idx >= fm->entry_count) {
            
            fb_fill_rect(cx, ry, cw, FM_ROW_H, FM_BG);
            continue;
        }

        fm_entry_t *e = &fm->entries[idx];
        uint32_t row_bg = (idx == fm->selected) ? FM_SEL_BG : FM_BG;
        fb_fill_rect(cx, ry, cw, FM_ROW_H, row_bg);

        
        uint32_t ic = fm_icon_color(e);
        char ich = fm_icon_char(e);
        fm_draw_icon(cx + 4, ry, ic, ich, row_bg);

        
        uint32_t name_fg = e->is_dir ? FM_DIR_FG : FM_FILE_FG;
        fb_draw_string(cx + FM_NAME_X, ry + 3, e->name, name_fg, row_bg);

        
        if (!e->is_dir) {
            char sizebuf[24];
            itoa_size(e->size, sizebuf);
            fb_draw_string(size_x, ry + 3, sizebuf, FM_SIZE_FG, row_bg);
        } else {
            fb_draw_string(size_x, ry + 3, "<DIR>", FM_DIR_FG, row_bg);
        }

        
        fb_draw_hline(cx, ry + FM_ROW_H - 1, cw, FB_RGB(38, 38, 52));
    }

    
    int bottom_y = y + visible_rows * FM_ROW_H;
    if (bottom_y < cy + ch) {
        fb_fill_rect(cx, bottom_y, cw, cy + ch - bottom_y, FM_BG);
    }

    
    if (fm->entry_count > visible_rows) {
        int sb_x = cx + cw - 6;
        int sb_h = list_h;
        int sb_y = y;
        fb_fill_rect(sb_x, sb_y, 6, sb_h, FB_RGB(35, 35, 50));

        int thumb_h = (visible_rows * sb_h) / fm->entry_count;
        if (thumb_h < 10) thumb_h = 10;
        int thumb_y = sb_y + (fm->scroll_offset * (sb_h - thumb_h)) /
                      (fm->entry_count - visible_rows);
        fb_fill_rect(sb_x, thumb_y, 6, thumb_h, FB_RGB(80, 80, 110));
    }
}

static void fm_key(int win_id, key_event_t *ev)
{
    gui_window_t *w = gui_get_window(win_id);
    if (!w || !w->userdata) return;
    fm_state_t *fm = (fm_state_t *)w->userdata;

    if (ev->extended) {
        switch (ev->scancode) {
        case 0x48: 
            if (fm->selected > 0) fm->selected--;
            else if (fm->entry_count > 0) fm->selected = 0;
            
            if (fm->selected < fm->scroll_offset)
                fm->scroll_offset = fm->selected;
            gui_invalidate(win_id);
            return;
        case 0x50: 
            if (fm->selected < fm->entry_count - 1) fm->selected++;
            else if (fm->entry_count > 0) fm->selected = fm->entry_count - 1;
            
            {
                int cw_val = gui_win_content_w(win_id);
                int ch_val = gui_win_content_h(win_id);
                (void)cw_val;
                int list_h = ch_val - FM_HEADER_H - FM_ROW_H;
                int visible = list_h / FM_ROW_H;
                if (fm->selected >= fm->scroll_offset + visible)
                    fm->scroll_offset = fm->selected - visible + 1;
            }
            gui_invalidate(win_id);
            return;
        case 0x49: 
            fm->scroll_offset -= 10;
            if (fm->scroll_offset < 0) fm->scroll_offset = 0;
            gui_invalidate(win_id);
            return;
        case 0x51: 
            fm->scroll_offset += 10;
            gui_invalidate(win_id);
            return;
        }
        return;
    }

    
    if (ev->ascii == '\n' && fm->selected >= 0 && fm->selected < fm->entry_count) {
        fm_entry_t *e = &fm->entries[fm->selected];
        if (e->is_dir) {
            fm_navigate(fm, e->name);
            gui_invalidate(win_id);
        }
        return;
    }

    
    if (ev->ascii == '\b') {
        fm_navigate(fm, "..");
        gui_invalidate(win_id);
        return;
    }

    
    if ((ev->ascii == 'd' || ev->ascii == 'D') && (ev->modifiers & KEY_MOD_CTRL)) {
        if (fm->selected >= 0 && fm->selected < fm->entry_count) {
            fm_entry_t *e = &fm->entries[fm->selected];
            if (!e->is_dir) {
                vfs_node_t *dir = vfs_lookup(fm->path);
                if (dir) {
                    vfs_unlink(dir, e->name);
                    fm_refresh(fm);
                    gui_invalidate(win_id);
                }
            }
        }
        return;
    }
}

static void fm_mouse(int win_id, int type, int mx, int my, int btn)
{
    gui_window_t *w = gui_get_window(win_id);
    if (!w || !w->userdata) return;
    fm_state_t *fm = (fm_state_t *)w->userdata;

    int cw = gui_win_content_w(win_id);
    int ch_val = gui_win_content_h(win_id);

    
    if (type == 4 || type == 5) { 
        if (type == 4) {
            fm->scroll_offset -= 3;
            if (fm->scroll_offset < 0) fm->scroll_offset = 0;
        } else {
            fm->scroll_offset += 3;
        }
        gui_invalidate(win_id);
        return;
    }

    
    fm->hover_back = (my >= 4 && my < 24 && mx >= 4 && mx < 44);
    fm->hover_del = (my >= 4 && my < 24 && mx >= 52 && mx < 100);

    if (type == MOUSE_EVENT_PRESS && btn == MOUSE_BUTTON_LEFT) {
        
        if (my >= 4 && my < 24 && mx >= 4 && mx < 44) {
            fm_navigate(fm, "..");
            gui_invalidate(win_id);
            return;
        }

        
        if (my >= 4 && my < 24 && mx >= 52 && mx < 100) {
            if (fm->selected >= 0 && fm->selected < fm->entry_count) {
                fm_entry_t *e = &fm->entries[fm->selected];
                if (!e->is_dir) {
                    vfs_node_t *dir = vfs_lookup(fm->path);
                    if (dir) {
                        vfs_unlink(dir, e->name);
                        fm_refresh(fm);
                    }
                }
            }
            gui_invalidate(win_id);
            return;
        }

        
        int list_y = FM_HEADER_H + FM_ROW_H;
        if (my >= list_y) {
            int row = (my - list_y) / FM_ROW_H;
            int idx = fm->scroll_offset + row;
            if (idx >= 0 && idx < fm->entry_count) {
                if (idx == fm->selected) {
                    
                    fm_entry_t *e = &fm->entries[idx];
                    if (e->is_dir) {
                        fm_navigate(fm, e->name);
                        gui_invalidate(win_id);
                        return;
                    }
                }
                fm->selected = idx;
            } else {
                fm->selected = -1;
            }
            gui_invalidate(win_id);
            return;
        }
    }

    (void)cw;
    (void)ch_val;
    gui_invalidate(win_id);
}

static void fm_destroy(int win_id)
{
    (void)win_id;
    
}

int gui_filemanager_create(void)
{
    int win_id = gui_create_window("File Manager", 150, 60, 480, 400,
                                    WIN_FLAG_CLOSABLE | WIN_FLAG_RESIZABLE);
    if (win_id < 0) return -1;

    fm_state_t *fm = (fm_state_t *)kmalloc(sizeof(fm_state_t));
    if (!fm) {
        gui_destroy_window(win_id);
        return -1;
    }
    memset(fm, 0, sizeof(fm_state_t));
    fm->win_id = win_id;
    fm->selected = -1;
    strcpy(fm->path, "/");

    gui_window_t *w = gui_get_window(win_id);
    w->userdata = fm;

    gui_set_paint_callback(win_id, fm_paint);
    gui_set_key_callback(win_id, fm_key);
    gui_set_mouse_callback(win_id, fm_mouse);
    w->on_destroy = fm_destroy;

    fm_refresh(fm);
    return win_id;
}
