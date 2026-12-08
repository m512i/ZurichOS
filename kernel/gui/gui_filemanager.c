/* ZurichOS GUI - File Manager
 * Full-featured file browser: multiple views, file ops, preview, hex viewer,
 * search, favorites sidebar, batch ops, context menu, dev mode panel.
 */

#include <gui/gui.h>
#include <gui/gui_internal.h>
#include <fs/vfs.h>
#include <kernel/elf.h>
#include <mm/heap.h>
#include <string.h>


#define FM_BG           GUI_COLOR_WINDOW_BG
#define FM_HEADER_BG    FB_RGB(38, 38, 38)
#define FM_SIDEBAR_BG   FB_RGB(28, 28, 28)
#define FM_PATH_FG      FB_RGB(220, 220, 220)
#define FM_PATH_EDIT_BG FB_RGB(22, 22, 22)
#define FM_LABEL_FG     FB_RGB(200, 200, 200)
#define FM_SIZE_FG      FB_RGB(130, 130, 130)
#define FM_DIR_FG       FB_RGB(230, 230, 230)
#define FM_FILE_FG      FB_RGB(180, 180, 180)
#define FM_SEL_BG       FB_RGB(45, 70, 100)
#define FM_SEL_FG       FB_RGB(255, 255, 255)
#define FM_HOVER_BG     FB_RGB(42, 42, 42)
#define FM_DIVIDER      FB_RGB(50, 50, 50)
#define FM_BTN_BG       FB_RGB(45, 45, 45)
#define FM_BTN_FG       FB_RGB(200, 200, 200)
#define FM_BTN_HOVER    FB_RGB(58, 58, 58)
#define FM_BTN_ACTIVE   FB_RGB(65, 65, 65)
#define FM_ACCENT       FB_RGB(96, 200, 255)
#define FM_DEL_FG       FB_RGB(200, 60, 60)
#define FM_ICON_DIR     FB_RGB(96, 200, 255)
#define FM_ICON_FILE    FB_RGB(150, 150, 150)
#define FM_ICON_EXE     FB_RGB(120, 220, 120)
#define FM_ICON_MUSIC   FB_RGB(220, 140, 255)
#define FM_ICON_IMG     FB_RGB(255, 180, 100)
#define FM_ICON_TEXT    FB_RGB(200, 200, 200)
#define FM_ICON_CFG     FB_RGB(180, 180, 100)
#define FM_PREVIEW_BG   FB_RGB(25, 25, 25)
#define FM_STATUS_BG    FB_RGB(35, 35, 35)
#define FM_STATUS_FG    FB_RGB(160, 160, 160)
#define FM_DIALOG_BG    FB_RGB(42, 42, 42)
#define FM_DIALOG_BORDER FB_RGB(80, 80, 80)
#define FM_CTX_BG       FB_RGB(38, 38, 38)
#define FM_CTX_BORDER   FB_RGB(60, 60, 60)
#define FM_CTX_HOVER    FB_RGB(50, 65, 85)
#define FM_CTX_FG       FB_RGB(210, 210, 210)


#define FM_ROW_H        20
#define FM_TOOLBAR_H    30
#define FM_PATH_H       24
#define FM_COLHDR_H     20
#define FM_STATUS_H     22
#define FM_SIDEBAR_W    130
#define FM_PREVIEW_W    200
#define FM_ICON_GRID_W  72
#define FM_ICON_GRID_H  68
#define FM_NAME_X       22
#define FM_MAX_ENTRIES  256
#define FM_MAX_PATH     256
#define FM_MAX_HIST     32
#define FM_MAX_FAVS     8
#define FM_MAX_CLIP     64
#define FM_SEARCH_MAX   64
#define FM_PREVIEW_LINES 48
#define FM_HEX_BYTES    256
#define FM_THUMB_MAX_W  180
#define FM_THUMB_MAX_H  120


#define VIEW_LIST       0
#define VIEW_DETAIL     1
#define VIEW_ICON       2
#define SORT_NAME       0
#define SORT_SIZE       1
#define SORT_TYPE       2
#define SORT_DATE       3
#define DIALOG_NONE         0
#define DIALOG_CONFIRM_DEL  1
#define DIALOG_RENAME       2
#define DIALOG_CREATE_FILE  3
#define DIALOG_CREATE_DIR   4
#define DIALOG_GOTO_PATH    5
#define CLIP_NONE   0
#define CLIP_COPY   1
#define CLIP_CUT    2
#define FTYPE_UNKNOWN 0
#define FTYPE_DIR     1
#define FTYPE_TEXT    2
#define FTYPE_EXE     3
#define FTYPE_IMAGE   4
#define FTYPE_AUDIO   5
#define FTYPE_CONFIG  6
#define FTYPE_BINARY  7
#define CTX_OPEN      0
#define CTX_RENAME    1
#define CTX_COPY      2
#define CTX_CUT       3
#define CTX_PASTE     4
#define CTX_DELETE    5
#define CTX_DUPLICATE 6
#define CTX_NEW_FILE  7
#define CTX_NEW_DIR   8
#define CTX_PROPS     9
#define CTX_COUNT     10


typedef struct {
    char name[VFS_MAX_NAME];
    uint32_t size;
    uint32_t mtime;
    uint32_t inode;
    uint32_t flags;
    uint32_t permissions;
    uint8_t is_dir;
    uint8_t ftype;
    uint8_t selected;
} fm_entry_t;

typedef struct {
    char path[FM_MAX_PATH];
    char label[16];
} fm_fav_t;

typedef struct {
    int win_id;
    char path[FM_MAX_PATH];
    fm_entry_t entries[FM_MAX_ENTRIES];
    int entry_count;
    int cursor;
    int scroll_offset;

    int view_mode;
    int sort_mode;
    int sort_asc;
    int show_hidden;
    int show_sidebar;
    int show_preview;
    int show_devmode;

    char history[FM_MAX_HIST][FM_MAX_PATH];
    int hist_count;
    int hist_pos;

    char clip_path[FM_MAX_PATH];
    char clip_names[FM_MAX_CLIP][VFS_MAX_NAME];
    int clip_count;
    int clip_op;

    int multi_sel_count;

    int dialog;
    char dialog_buf[128];
    int dialog_cursor;
    int dialog_target;

    int ctx_active;
    int ctx_x, ctx_y;
    int ctx_hover;
    int ctx_target;

    int search_active;
    char search_buf[FM_SEARCH_MAX];

    char preview_buf[FM_PREVIEW_LINES * 80];
    int preview_lines;
    uint8_t hex_buf[FM_HEX_BYTES];
    int hex_len;
    int preview_hex;

    uint32_t *thumb_pixels;
    int thumb_w, thumb_h;
    int thumb_valid;

    fm_fav_t favs[FM_MAX_FAVS];
    int fav_count;
    int fav_hover;

    int hover_btn;

    int dev_readdir_calls;
    int dev_finddir_calls;
    int dev_read_calls;
    int dev_read_bytes;
} fm_state_t;


static void fm_paint(int win_id, int cx, int cy, int cw, int ch);
static void fm_key(int win_id, key_event_t *ev);
static void fm_mouse(int win_id, int type, int mx, int my, int btn);
static void fm_destroy(int win_id);
static void fm_refresh(fm_state_t *fm);
static void fm_sort(fm_state_t *fm);
static void fm_update_preview(fm_state_t *fm);


static void itoa_simple(int val, char *buf)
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

static void itoa_size(uint32_t val, char *buf)
{
    if (val < 1024) {
        int i = 0; char tmp[12];
        if (val == 0) { buf[0]='0'; buf[1]=' '; buf[2]='B'; buf[3]='\0'; return; }
        while (val > 0) { tmp[i++] = '0' + (val % 10); val /= 10; }
        int j; for (j = 0; j < i; j++) buf[j] = tmp[i-1-j];
        buf[j++]=' '; buf[j++]='B'; buf[j]='\0';
    } else if (val < 1024*1024) {
        uint32_t kb = val / 1024;
        int i = 0; char tmp[12];
        while (kb > 0) { tmp[i++] = '0' + (kb % 10); kb /= 10; }
        int j; for (j = 0; j < i; j++) buf[j] = tmp[i-1-j];
        buf[j++]=' '; buf[j++]='K'; buf[j++]='B'; buf[j]='\0';
    } else {
        uint32_t mb = val / (1024*1024);
        uint32_t frac = (val % (1024*1024)) * 10 / (1024*1024);
        int i = 0; char tmp[12];
        if (mb == 0) tmp[i++] = '0';
        else while (mb > 0) { tmp[i++] = '0' + (mb % 10); mb /= 10; }
        int j; for (j = 0; j < i; j++) buf[j] = tmp[i-1-j];
        buf[j++]='.'; buf[j++]='0'+frac;
        buf[j++]=' '; buf[j++]='M'; buf[j++]='B'; buf[j]='\0';
    }
}

static int str_ends_with(const char *str, const char *suffix)
{
    int slen = strlen(str), xlen = strlen(suffix);
    if (xlen > slen) return 0;
    for (int i = 0; i < xlen; i++) {
        char a = str[slen-xlen+i], b = suffix[i];
        if (a >= 'a' && a <= 'z') a -= 32;
        if (b >= 'a' && b <= 'z') b -= 32;
        if (a != b) return 0;
    }
    return 1;
}

static int str_contains_ci(const char *hay, const char *needle)
{
    int hlen = strlen(hay), nlen = strlen(needle);
    if (nlen > hlen || nlen == 0) return 0;
    for (int i = 0; i <= hlen - nlen; i++) {
        int ok = 1;
        for (int j = 0; j < nlen; j++) {
            char a = hay[i+j], b = needle[j];
            if (a >= 'a' && a <= 'z') a -= 32;
            if (b >= 'a' && b <= 'z') b -= 32;
            if (a != b) { ok = 0; break; }
        }
        if (ok) return 1;
    }
    return 0;
}

static int strcasecmp_fm(const char *a, const char *b)
{
    while (*a && *b) {
        char ca = *a, cb = *b;
        if (ca >= 'a' && ca <= 'z') ca -= 32;
        if (cb >= 'a' && cb <= 'z') cb -= 32;
        if (ca != cb) return ca - cb;
        a++; b++;
    }
    char ca = *a, cb = *b;
    if (ca >= 'a' && ca <= 'z') ca -= 32;
    if (cb >= 'a' && cb <= 'z') cb -= 32;
    return ca - cb;
}

static int fm_get_file_type(const char *name)
{
    if (str_ends_with(name, ".ELF") || str_ends_with(name, ".BIN"))
        return FTYPE_EXE;
    if (str_ends_with(name, ".WAV") || str_ends_with(name, ".MP3"))
        return FTYPE_AUDIO;
    if (str_ends_with(name, ".BMP") || str_ends_with(name, ".PNG") ||
        str_ends_with(name, ".JPG"))
        return FTYPE_IMAGE;
    if (str_ends_with(name, ".TXT") || str_ends_with(name, ".LOG") ||
        str_ends_with(name, ".MD") || str_ends_with(name, ".C") ||
        str_ends_with(name, ".H") || str_ends_with(name, ".SH") ||
        str_ends_with(name, ".ASM") || str_ends_with(name, ".S"))
        return FTYPE_TEXT;
    if (str_ends_with(name, ".CFG") || str_ends_with(name, ".INI") ||
        str_ends_with(name, ".CONF"))
        return FTYPE_CONFIG;
    return FTYPE_UNKNOWN;
}

static void fm_launch_file(fm_state_t *fm, int idx)
{
    if (idx < 0 || idx >= fm->entry_count) return;
    fm_entry_t *e = &fm->entries[idx];
    if (e->is_dir) return;

    char full[FM_MAX_PATH + VFS_MAX_NAME];
    strcpy(full, fm->path);
    int plen = strlen(full);
    if (plen > 1 && full[plen-1] != '/') strcat(full, "/");
    strcat(full, e->name);

    vfs_node_t *node = vfs_lookup(full);
    if (!node) return;

    uint8_t magic[4];
    if (vfs_read(node, 0, 4, magic) != 4) return;
    if (magic[0] != 0x7F || magic[1] != 'E' || magic[2] != 'L' || magic[3] != 'F')
        return;

    user_process_t *proc = elf_load_from_file(full);
    if (!proc) return;

    gui_needs_redraw = 1;
    gui_invalidate(fm->win_id);
    elf_execute(proc);
}

static uint32_t fm_type_color(int ft)
{
    switch (ft) {
    case FTYPE_DIR:    return FM_ICON_DIR;
    case FTYPE_EXE:    return FM_ICON_EXE;
    case FTYPE_AUDIO:  return FM_ICON_MUSIC;
    case FTYPE_IMAGE:  return FM_ICON_IMG;
    case FTYPE_TEXT:   return FM_ICON_TEXT;
    case FTYPE_CONFIG: return FM_ICON_CFG;
    default:           return FM_ICON_FILE;
    }
}

static char fm_type_glyph(int ft)
{
    switch (ft) {
    case FTYPE_DIR:    return 'D';
    case FTYPE_EXE:    return 'X';
    case FTYPE_AUDIO:  return '~';
    case FTYPE_IMAGE:  return '#';
    case FTYPE_TEXT:   return 'T';
    case FTYPE_CONFIG: return '%';
    default:           return '-';
    }
}

static const char *fm_type_label(int ft)
{
    switch (ft) {
    case FTYPE_DIR:    return "Directory";
    case FTYPE_EXE:    return "Executable";
    case FTYPE_AUDIO:  return "Audio";
    case FTYPE_IMAGE:  return "Image";
    case FTYPE_TEXT:   return "Text";
    case FTYPE_CONFIG: return "Config";
    default:           return "File";
    }
}


static void fm_history_push(fm_state_t *fm)
{
    if (fm->hist_pos > 0 &&
        strcmp(fm->history[fm->hist_pos - 1], fm->path) == 0)
        return;
    if (fm->hist_pos < FM_MAX_HIST) {
        strcpy(fm->history[fm->hist_pos], fm->path);
        fm->hist_pos++;
        fm->hist_count = fm->hist_pos;
    }
}

static void fm_history_back(fm_state_t *fm)
{
    if (fm->hist_pos <= 1) return;
    fm->hist_pos--;
    strcpy(fm->path, fm->history[fm->hist_pos - 1]);
    fm_refresh(fm);
}

static void fm_history_forward(fm_state_t *fm)
{
    if (fm->hist_pos >= fm->hist_count) return;
    strcpy(fm->path, fm->history[fm->hist_pos]);
    fm->hist_pos++;
    fm_refresh(fm);
}

static void fm_navigate_to(fm_state_t *fm, const char *path)
{
    fm_history_push(fm);
    strncpy(fm->path, path, FM_MAX_PATH - 1);
    fm->path[FM_MAX_PATH - 1] = '\0';
    fm_refresh(fm);
    fm_history_push(fm);
}

static void fm_navigate_child(fm_state_t *fm, const char *name)
{
    fm_history_push(fm);
    int len = strlen(fm->path);
    if (len > 1 && fm->path[len-1] != '/') strcat(fm->path, "/");
    strcat(fm->path, name);
    fm_refresh(fm);
    fm_history_push(fm);
}

static void fm_navigate_up(fm_state_t *fm)
{
    int len = strlen(fm->path);
    if (len <= 1) return;
    fm_history_push(fm);
    if (fm->path[len-1] == '/' && len > 1) fm->path[--len] = '\0';
    char *last = fm->path + len - 1;
    while (last > fm->path && *last != '/') last--;
    if (last == fm->path) fm->path[1] = '\0';
    else *last = '\0';
    fm_refresh(fm);
    fm_history_push(fm);
}


static void fm_sort(fm_state_t *fm)
{
    for (int i = 0; i < fm->entry_count - 1; i++) {
        for (int j = i + 1; j < fm->entry_count; j++) {
            fm_entry_t *a = &fm->entries[i], *b = &fm->entries[j];
            int swap = 0;
            if (a->is_dir != b->is_dir) {
                swap = (a->is_dir < b->is_dir);
            } else {
                int cmp = 0;
                switch (fm->sort_mode) {
                case SORT_NAME: cmp = strcasecmp_fm(a->name, b->name); break;
                case SORT_SIZE: cmp = (int)a->size - (int)b->size; break;
                case SORT_TYPE: cmp = a->ftype - b->ftype;
                    if (!cmp) cmp = strcasecmp_fm(a->name, b->name);
                    break;
                case SORT_DATE: cmp = (int)a->mtime - (int)b->mtime; break;
                default: cmp = strcasecmp_fm(a->name, b->name); break;
                }
                swap = fm->sort_asc ? (cmp > 0) : (cmp < 0);
            }
            if (swap) {
                fm_entry_t tmp = fm->entries[i];
                fm->entries[i] = fm->entries[j];
                fm->entries[j] = tmp;
            }
        }
    }
}

static void fm_refresh(fm_state_t *fm)
{
    fm->entry_count = 0;
    fm->cursor = -1;
    fm->scroll_offset = 0;
    fm->multi_sel_count = 0;
    fm->ctx_active = 0;
    fm->dev_readdir_calls = 0;
    fm->dev_finddir_calls = 0;

    vfs_node_t *dir = vfs_lookup(fm->path);
    if (!dir) return;

    uint32_t idx = 0;
    dirent_t *de;
    while ((de = vfs_readdir(dir, idx)) != NULL && fm->entry_count < FM_MAX_ENTRIES) {
        fm->dev_readdir_calls++;
        idx++;
        if (strcmp(de->name, ".") == 0 || strcmp(de->name, "..") == 0)
            continue;
        if (!fm->show_hidden && de->name[0] == '.')
            continue;

        fm_entry_t *e = &fm->entries[fm->entry_count];
        strncpy(e->name, de->name, VFS_MAX_NAME - 1);
        e->name[VFS_MAX_NAME - 1] = '\0';
        e->selected = 0;

        vfs_node_t *child = vfs_finddir(dir, de->name);
        fm->dev_finddir_calls++;
        if (child) {
            e->is_dir = (child->flags & VFS_DIRECTORY) ? 1 : 0;
            e->size = child->length;
            e->mtime = child->mtime;
            e->inode = child->inode;
            e->flags = child->flags;
            e->permissions = child->permissions;
            e->ftype = e->is_dir ? FTYPE_DIR : fm_get_file_type(e->name);
        } else {
            e->is_dir = 0; e->size = 0; e->mtime = 0;
            e->inode = 0; e->flags = 0; e->permissions = 0;
            e->ftype = fm_get_file_type(e->name);
        }
        fm->entry_count++;
    }
    fm_sort(fm);
}


static void fm_update_preview(fm_state_t *fm)
{
    fm->preview_lines = 0;
    fm->hex_len = 0;
    fm->preview_hex = 0;
    fm->thumb_valid = 0;
    if (fm->cursor < 0 || fm->cursor >= fm->entry_count) return;
    fm_entry_t *e = &fm->entries[fm->cursor];
    if (e->is_dir) return;

    char fpath[FM_MAX_PATH + VFS_MAX_NAME];
    strcpy(fpath, fm->path);
    int plen = strlen(fpath);
    if (plen > 1 && fpath[plen-1] != '/') strcat(fpath, "/");
    strcat(fpath, e->name);

    vfs_node_t *node = vfs_lookup(fpath);
    if (!node) return;
    fm->dev_read_calls++;

    int rsz = (int)node->length < FM_HEX_BYTES ? (int)node->length : FM_HEX_BYTES;
    if (rsz <= 0) return;
    int rd = vfs_read(node, 0, rsz, fm->hex_buf);
    if (rd <= 0) return;
    fm->hex_len = rd;
    fm->dev_read_bytes += rd;

    int binary = 0;
    for (int i = 0; i < rd && i < 64; i++) {
        uint8_t c = fm->hex_buf[i];
        if (c < 0x09 || (c > 0x0D && c < 0x20 && c != 0x1B)) { binary = 1; break; }
    }
    if (e->ftype == FTYPE_IMAGE && rd >= 30 &&
        fm->hex_buf[0] == 'B' && fm->hex_buf[1] == 'M') {

        fm->preview_hex = 0;
        fm->thumb_valid = 0;
        uint32_t bmp_fsize = fm->hex_buf[2] | (fm->hex_buf[3]<<8) |
                             (fm->hex_buf[4]<<16) | (fm->hex_buf[5]<<24);
        uint32_t data_off = fm->hex_buf[10] | (fm->hex_buf[11]<<8) |
                            (fm->hex_buf[12]<<16) | (fm->hex_buf[13]<<24);
        int32_t bmp_w = fm->hex_buf[18] | (fm->hex_buf[19]<<8) |
                        (fm->hex_buf[20]<<16) | (fm->hex_buf[21]<<24);
        int32_t bmp_h = fm->hex_buf[22] | (fm->hex_buf[23]<<8) |
                        (fm->hex_buf[24]<<16) | (fm->hex_buf[25]<<24);
        uint16_t bpp = fm->hex_buf[28] | (fm->hex_buf[29]<<8);
        int line = 0;
        char tmp[80];
        strcpy(&fm->preview_buf[line*80], "[BMP Image]"); line++;
        strcpy(tmp, "Width:  "); itoa_simple(bmp_w, tmp+8);
        strcpy(&fm->preview_buf[line*80], tmp); line++;
        strcpy(tmp, "Height: "); itoa_simple(bmp_h < 0 ? -bmp_h : bmp_h, tmp+8);
        strcpy(&fm->preview_buf[line*80], tmp); line++;
        strcpy(tmp, "BPP:    "); itoa_simple(bpp, tmp+8);
        strcpy(&fm->preview_buf[line*80], tmp); line++;
        strcpy(tmp, "FileSz: "); itoa_size(bmp_fsize, tmp+8);
        strcpy(&fm->preview_buf[line*80], tmp); line++;
        fm->preview_lines = line;


        int abs_h = bmp_h < 0 ? -bmp_h : bmp_h;
        int flip = (bmp_h > 0);
        if (bmp_w > 0 && abs_h > 0 && (bpp == 24 || bpp == 32) &&
            bmp_w < 8192 && abs_h < 8192) {

            int tw = FM_THUMB_MAX_W, th = FM_THUMB_MAX_H;
            if (bmp_w * th > abs_h * tw)
                th = (abs_h * tw) / bmp_w;
            else
                tw = (bmp_w * th) / abs_h;
            if (tw < 1) tw = 1;
            if (th < 1) th = 1;


            if (fm->thumb_pixels) kfree(fm->thumb_pixels);
            fm->thumb_pixels = (uint32_t *)kmalloc(tw * th * 4);
            if (fm->thumb_pixels) {
                fm->thumb_w = tw;
                fm->thumb_h = th;
                int bytes_per_px = bpp / 8;
                int row_bytes = bmp_w * bytes_per_px;
                int row_padded = (row_bytes + 3) & ~3;

                uint8_t *rowbuf = (uint8_t *)kmalloc(row_padded);
                if (rowbuf) {
                    for (int ty = 0; ty < th; ty++) {
                        int src_y = (ty * abs_h) / th;
                        int file_row = flip ? (abs_h - 1 - src_y) : src_y;
                        uint32_t row_off = data_off + (uint32_t)file_row * row_padded;
                        int rr = vfs_read(node, row_off, row_padded, rowbuf);
                        if (rr < bytes_per_px) {

                            for (int tx = 0; tx < tw; tx++)
                                fm->thumb_pixels[ty * tw + tx] = 0;
                            continue;
                        }
                        for (int tx = 0; tx < tw; tx++) {
                            int src_x = (tx * bmp_w) / tw;
                            int off2 = src_x * bytes_per_px;
                            if (off2 + 2 < rr) {
                                uint8_t b = rowbuf[off2];
                                uint8_t g = rowbuf[off2+1];
                                uint8_t r = rowbuf[off2+2];
                                fm->thumb_pixels[ty * tw + tx] = FB_RGB(r, g, b);
                            } else {
                                fm->thumb_pixels[ty * tw + tx] = 0;
                            }
                        }
                    }
                    kfree(rowbuf);
                    fm->thumb_valid = 1;
                } else {
                    kfree(fm->thumb_pixels);
                    fm->thumb_pixels = NULL;
                }
            }
        }
    } else if (binary || e->ftype == FTYPE_EXE) {
        fm->preview_hex = 1;
    } else {
        int line = 0, col = 0;
        for (int i = 0; i < rd && line < FM_PREVIEW_LINES; i++) {
            if (fm->hex_buf[i] == '\n' || col >= 78) {
                fm->preview_buf[line * 80 + col] = '\0';
                line++; col = 0;
            } else if (fm->hex_buf[i] >= 0x20 || fm->hex_buf[i] == '\t') {
                fm->preview_buf[line * 80 + col++] = fm->hex_buf[i];
            }
        }
        if (col > 0 && line < FM_PREVIEW_LINES) {
            fm->preview_buf[line * 80 + col] = '\0';
            line++;
        }
        fm->preview_lines = line;
    }
}


static void fm_do_delete(fm_state_t *fm, int idx)
{
    if (idx < 0 || idx >= fm->entry_count) return;
    vfs_node_t *dir = vfs_lookup(fm->path);
    if (!dir) return;
    vfs_unlink(dir, fm->entries[idx].name);
    fm_refresh(fm);
}

static void fm_do_batch_delete(fm_state_t *fm)
{
    vfs_node_t *dir = vfs_lookup(fm->path);
    if (!dir) return;
    for (int i = fm->entry_count - 1; i >= 0; i--) {
        if (fm->entries[i].selected)
            vfs_unlink(dir, fm->entries[i].name);
    }
    fm_refresh(fm);
}

static void fm_do_create_file(fm_state_t *fm, const char *name)
{
    vfs_node_t *dir = vfs_lookup(fm->path);
    if (!dir || !name[0]) return;
    vfs_create(dir, name, VFS_FILE);
    fm_refresh(fm);
}

static void fm_do_create_dir(fm_state_t *fm, const char *name)
{
    vfs_node_t *dir = vfs_lookup(fm->path);
    if (!dir || !name[0]) return;
    vfs_create(dir, name, VFS_DIRECTORY);
    fm_refresh(fm);
}

static void fm_do_rename(fm_state_t *fm, int idx, const char *newname)
{
    if (idx < 0 || idx >= fm->entry_count || !newname[0]) return;
    fm_entry_t *e = &fm->entries[idx];
    vfs_node_t *dir = vfs_lookup(fm->path);
    if (!dir) return;
    vfs_node_t *src = vfs_finddir(dir, e->name);
    if (!src) return;

    if (e->is_dir) {
        vfs_create(dir, newname, VFS_DIRECTORY);
    } else {
        vfs_create(dir, newname, VFS_FILE);
        vfs_node_t *dst = vfs_finddir(dir, newname);
        if (dst && src->length > 0) {
            uint32_t chunksz = src->length < 65536 ? src->length : 65536;
            uint8_t *buf = (uint8_t *)kmalloc(chunksz);
            if (buf) {
                uint32_t off = 0;
                while (off < src->length) {
                    uint32_t n = src->length - off;
                    if (n > chunksz) n = chunksz;
                    int rd = vfs_read(src, off, n, buf);
                    if (rd <= 0) break;
                    vfs_write(dst, off, rd, buf);
                    off += rd;
                }
                kfree(buf);
            }
        }
        vfs_unlink(dir, e->name);
    }
    fm_refresh(fm);
}

static void fm_do_copy_to_clip(fm_state_t *fm, int op)
{
    strcpy(fm->clip_path, fm->path);
    fm->clip_count = 0;
    fm->clip_op = op;
    for (int i = 0; i < fm->entry_count && fm->clip_count < FM_MAX_CLIP; i++) {
        if (fm->entries[i].selected || i == fm->cursor)
            strcpy(fm->clip_names[fm->clip_count++], fm->entries[i].name);
    }
}

static void fm_do_paste(fm_state_t *fm)
{
    if (fm->clip_count == 0) return;
    vfs_node_t *sdir = vfs_lookup(fm->clip_path);
    vfs_node_t *ddir = vfs_lookup(fm->path);
    if (!sdir || !ddir) return;

    for (int i = 0; i < fm->clip_count; i++) {
        vfs_node_t *src = vfs_finddir(sdir, fm->clip_names[i]);
        if (!src || (src->flags & VFS_DIRECTORY)) continue;
        vfs_create(ddir, fm->clip_names[i], VFS_FILE);
        vfs_node_t *dst = vfs_finddir(ddir, fm->clip_names[i]);
        if (dst && src->length > 0) {
            uint32_t chunksz = src->length < 65536 ? src->length : 65536;
            uint8_t *buf = (uint8_t *)kmalloc(chunksz);
            if (buf) {
                uint32_t off = 0;
                while (off < src->length) {
                    uint32_t n = src->length - off;
                    if (n > chunksz) n = chunksz;
                    int rd = vfs_read(src, off, n, buf);
                    if (rd <= 0) break;
                    vfs_write(dst, off, rd, buf);
                    off += rd;
                }
                kfree(buf);
            }
        }
        if (fm->clip_op == CLIP_CUT)
            vfs_unlink(sdir, fm->clip_names[i]);
    }
    if (fm->clip_op == CLIP_CUT) fm->clip_count = 0;
    fm_refresh(fm);
}

static void fm_do_duplicate(fm_state_t *fm, int idx)
{
    if (idx < 0 || idx >= fm->entry_count) return;
    fm_entry_t *e = &fm->entries[idx];
    if (e->is_dir) return;
    vfs_node_t *dir = vfs_lookup(fm->path);
    if (!dir) return;

    char newname[VFS_MAX_NAME];
    int dot = -1;
    for (int i = strlen(e->name) - 1; i >= 0; i--)
        if (e->name[i] == '.') { dot = i; break; }
    if (dot > 0) {
        strncpy(newname, e->name, dot); newname[dot] = '\0';
        strcat(newname, "_copy"); strcat(newname, e->name + dot);
    } else {
        strcpy(newname, e->name); strcat(newname, "_copy");
    }

    vfs_create(dir, newname, VFS_FILE);
    vfs_node_t *src = vfs_finddir(dir, e->name);
    vfs_node_t *dst = vfs_finddir(dir, newname);
    if (src && dst && src->length > 0) {
        uint32_t chunksz = src->length < 65536 ? src->length : 65536;
        uint8_t *buf = (uint8_t *)kmalloc(chunksz);
        if (buf) {
            uint32_t off = 0;
            while (off < src->length) {
                uint32_t n = src->length - off;
                if (n > chunksz) n = chunksz;
                int rd = vfs_read(src, off, n, buf);
                if (rd <= 0) break;
                vfs_write(dst, off, rd, buf);
                off += rd;
            }
            kfree(buf);
        }
    }
    fm_refresh(fm);
}


static void fm_clear_sel(fm_state_t *fm)
{
    for (int i = 0; i < fm->entry_count; i++) fm->entries[i].selected = 0;
    fm->multi_sel_count = 0;
}

static void fm_toggle_sel(fm_state_t *fm, int idx)
{
    if (idx < 0 || idx >= fm->entry_count) return;
    fm->entries[idx].selected = !fm->entries[idx].selected;
    fm->multi_sel_count = 0;
    for (int i = 0; i < fm->entry_count; i++)
        if (fm->entries[i].selected) fm->multi_sel_count++;
}


static void fm_select_range(fm_state_t *fm, int a, int b) __attribute__((unused));
static void fm_select_range(fm_state_t *fm, int a, int b)
{
    if (a > b) { int t = a; a = b; b = t; }
    for (int i = a; i <= b && i < fm->entry_count; i++)
        fm->entries[i].selected = 1;
    fm->multi_sel_count = 0;
    for (int i = 0; i < fm->entry_count; i++)
        if (fm->entries[i].selected) fm->multi_sel_count++;
}


static void fm_init_favs(fm_state_t *fm)
{
    fm->fav_count = 0;
    strcpy(fm->favs[fm->fav_count].path, "/"); strcpy(fm->favs[fm->fav_count].label, "/ Root"); fm->fav_count++;
    strcpy(fm->favs[fm->fav_count].path, "/dev"); strcpy(fm->favs[fm->fav_count].label, "Devices"); fm->fav_count++;
    strcpy(fm->favs[fm->fav_count].path, "/proc"); strcpy(fm->favs[fm->fav_count].label, "Proc"); fm->fav_count++;
    strcpy(fm->favs[fm->fav_count].path, "/disks/hda"); strcpy(fm->favs[fm->fav_count].label, "Disk (hda)"); fm->fav_count++;
    strcpy(fm->favs[fm->fav_count].path, "/tmp"); strcpy(fm->favs[fm->fav_count].label, "Temp"); fm->fav_count++;
    strcpy(fm->favs[fm->fav_count].path, "/home/user"); strcpy(fm->favs[fm->fav_count].label, "Home"); fm->fav_count++;
    strcpy(fm->favs[fm->fav_count].path, "/disks/hdb"); strcpy(fm->favs[fm->fav_count].label, "Disk (hdb)"); fm->fav_count++;
    strcpy(fm->favs[fm->fav_count].path, "/disks/hdb/SHOTS"); strcpy(fm->favs[fm->fav_count].label, "Screenshots"); fm->fav_count++;
}


static int fm_vis_rows(int ch)
{
    int h = ch - FM_TOOLBAR_H - FM_PATH_H - FM_COLHDR_H - FM_STATUS_H;
    int r = h / FM_ROW_H;
    return r > 0 ? r : 1;
}

static void fm_ensure_visible(fm_state_t *fm, int ch)
{
    int vis = fm_vis_rows(ch);
    if (fm->cursor < fm->scroll_offset)
        fm->scroll_offset = fm->cursor;
    if (fm->cursor >= fm->scroll_offset + vis)
        fm->scroll_offset = fm->cursor - vis + 1;
    if (fm->scroll_offset < 0) fm->scroll_offset = 0;
}


static int fm_draw_btn(int x, int y, int w, const char *label, int hover, int active)
{
    uint32_t bg = active ? FM_BTN_ACTIVE : (hover ? FM_BTN_HOVER : FM_BTN_BG);
    fb_fill_rect(x, y, w, 22, bg);
    fb_draw_rect(x, y, w, 22, FM_DIVIDER);
    int tx = x + (w - fb_text_width(label)) / 2;
    fb_draw_string(tx, y + 4, label, FM_BTN_FG, bg);
    return x + w + 2;
}


static void fm_paint(int win_id, int cx, int cy, int cw, int ch)
{
    gui_window_t *w = gui_get_window(win_id);
    if (!w || !w->userdata) return;
    fm_state_t *fm = (fm_state_t *)w->userdata;

    int y = cy;
    int sidebar_w = fm->show_sidebar ? FM_SIDEBAR_W : 0;
    int preview_w = fm->show_preview ? FM_PREVIEW_W : 0;
    int list_w = cw - sidebar_w - preview_w;
    int list_x = cx + sidebar_w;


    fb_fill_rect(cx, y, cw, FM_TOOLBAR_H, FM_HEADER_BG);
    {
        int bx = cx + 4, by = y + 4;
        bx = fm_draw_btn(bx, by, 22, "<", fm->hover_btn==1, 0);
        bx = fm_draw_btn(bx, by, 22, ">", fm->hover_btn==2, 0);
        bx = fm_draw_btn(bx, by, 28, "Up", fm->hover_btn==3, 0);
        bx = fm_draw_btn(bx, by, 22, "/", fm->hover_btn==4, 0);
        bx += 4;
        bx = fm_draw_btn(bx, by, 32, "+F", fm->hover_btn==5, 0);
        bx = fm_draw_btn(bx, by, 32, "+D", fm->hover_btn==6, 0);
        bx = fm_draw_btn(bx, by, 36, "Ren", fm->hover_btn==7, 0);
        bx = fm_draw_btn(bx, by, 36, "Del", fm->hover_btn==8, 0);
        bx += 4;
        const char *vl = fm->view_mode==VIEW_LIST ? "[L]" :
                         fm->view_mode==VIEW_DETAIL ? "[D]" : "[I]";
        bx = fm_draw_btn(bx, by, 30, vl, fm->hover_btn==9, 0);
        bx = fm_draw_btn(bx, by, 22, "?", fm->hover_btn==10, fm->show_preview);
        bx = fm_draw_btn(bx, by, 22, "S", fm->hover_btn==11, fm->search_active);
        (void)bx;

        int rx = cx + cw - 4;
        rx -= 28; fm_draw_btn(rx, by, 26, fm->show_devmode?"Dv":"dv", fm->hover_btn==14, fm->show_devmode);
        rx -= 30; fm_draw_btn(rx, by, 28, fm->show_hidden?".*":"  ", fm->hover_btn==13, fm->show_hidden);
        rx -= 30; fm_draw_btn(rx, by, 28, fm->show_sidebar?"[]":"][", fm->hover_btn==12, fm->show_sidebar);
    }
    y += FM_TOOLBAR_H;


    fb_fill_rect(cx, y, cw, FM_PATH_H, FM_HEADER_BG);
    fb_draw_hline(cx, y, cw, FM_DIVIDER);
    if (fm->dialog == DIALOG_GOTO_PATH) {
        fb_fill_rect(list_x + 4, y+2, list_w-8, FM_PATH_H-4, FM_PATH_EDIT_BG);
        fb_draw_rect(list_x + 4, y+2, list_w-8, FM_PATH_H-4, FM_ACCENT);
        fb_draw_string(list_x + 8, y+5, fm->dialog_buf, FM_PATH_FG, FM_PATH_EDIT_BG);
        fb_fill_rect(list_x + 8 +
                     fb_text_width_n(fm->dialog_buf, fm->dialog_cursor),
                     y+4, 1, 14, FM_ACCENT);
    } else {

        int bx = list_x + 8;
        char seg[FM_MAX_PATH];
        strcpy(seg, fm->path);
        char *p = seg, *tok;
        fb_draw_char(bx, y+5, '/', FM_ACCENT, FM_HEADER_BG);
        bx += 12;
        if (seg[0] == '/') p++;
        while (*p) {
            tok = p;
            while (*p && *p != '/') p++;
            if (*p == '/') { *p = '\0'; p++; }
            fb_draw_string(bx, y+5, tok, FM_PATH_FG, FM_HEADER_BG);
            bx += fb_text_width(tok);
            if (*p) {
                fb_draw_string(bx, y+5, " > ", FM_SIZE_FG, FM_HEADER_BG);
                bx += fb_text_width(" > ");
            }
        }
    }
    if (fm->search_active) {
        int sx = cx + cw - 180;
        fb_fill_rect(sx, y+2, 176, FM_PATH_H-4, FB_RGB(30,30,30));
        fb_draw_rect(sx, y+2, 176, FM_PATH_H-4, FM_ACCENT);
        fb_draw_string(sx+4, y+5, fm->search_buf[0] ? fm->search_buf : "Search...",
                       fm->search_buf[0] ? FM_PATH_FG : FM_SIZE_FG, FB_RGB(30,30,30));
    }
    y += FM_PATH_H;


    if (fm->show_sidebar) {
        int sh = ch - (y - cy) - FM_STATUS_H;
        fb_fill_rect(cx, y, sidebar_w, sh, FM_SIDEBAR_BG);
        fb_draw_vline(cx + sidebar_w - 1, y, sh, FM_DIVIDER);
        int sy = y + 4;
        fb_draw_string(cx+8, sy, "Favorites", FM_ACCENT, FM_SIDEBAR_BG);
        sy += 18;
        for (int i = 0; i < fm->fav_count && sy+16 < cy+ch-FM_STATUS_H; i++) {
            uint32_t fbg = (i == fm->fav_hover) ? FB_RGB(40,40,40) : FM_SIDEBAR_BG;
            int cur = (strcmp(fm->path, fm->favs[i].path) == 0);
            fb_fill_rect(cx+2, sy, sidebar_w-4, 16, fbg);
            if (cur) fb_fill_rect(cx+2, sy, 3, 16, FM_ACCENT);
            fb_draw_string(cx+10, sy+1, fm->favs[i].label,
                           cur ? FM_ACCENT : FB_RGB(180,180,180), fbg);
            sy += 16;
        }
    }


    fb_fill_rect(list_x, y, list_w, FM_COLHDR_H, FB_RGB(35,35,35));
    {
        const char *si = fm->sort_asc ? "^" : "v";
        uint32_t nc = fm->sort_mode==SORT_NAME ? FM_ACCENT : FM_SIZE_FG;
        uint32_t sc = fm->sort_mode==SORT_SIZE ? FM_ACCENT : FM_SIZE_FG;
        uint32_t tc = fm->sort_mode==SORT_TYPE ? FM_ACCENT : FM_SIZE_FG;
        uint32_t dc = fm->sort_mode==SORT_DATE ? FM_ACCENT : FM_SIZE_FG;
        uint32_t hbg = FB_RGB(35,35,35);
        fb_draw_string(list_x+FM_NAME_X, y+3, "Name", nc, hbg);
        if (fm->sort_mode==SORT_NAME) fb_draw_string(list_x+FM_NAME_X+36, y+3, si, nc, hbg);

        if (fm->view_mode == VIEW_DETAIL) {
            int tw = list_w - preview_w;
            int tx = list_x + tw - 260;
            int szx = list_x + tw - 160;
            int dtx = list_x + tw - 70;
            if (tx < list_x+80) tx = list_x+80;
            if (szx < tx+50) szx = tx+50;
            fb_draw_string(tx, y+3, "Type", tc, hbg);
            if (fm->sort_mode==SORT_TYPE) fb_draw_string(tx+36, y+3, si, tc, hbg);
            fb_draw_string(szx, y+3, "Size", sc, hbg);
            if (fm->sort_mode==SORT_SIZE) fb_draw_string(szx+36, y+3, si, sc, hbg);
            fb_draw_string(dtx, y+3, "Time", dc, hbg);
            if (fm->sort_mode==SORT_DATE) fb_draw_string(dtx+36, y+3, si, dc, hbg);
        } else {
            int szx = list_x + list_w - preview_w - 80;
            if (szx < list_x+80) szx = list_x+80;
            fb_draw_string(szx, y+3, "Size", sc, hbg);
            if (fm->sort_mode==SORT_SIZE) fb_draw_string(szx+36, y+3, si, sc, hbg);
        }
    }
    y += FM_COLHDR_H;
    fb_draw_hline(list_x, y, list_w, FM_DIVIDER);


    if (fm->view_mode == VIEW_LIST || fm->view_mode == VIEW_DETAIL) {
        int list_h = ch - (y - cy) - FM_STATUS_H;
        int vis = list_h / FM_ROW_H;
        if (vis < 1) vis = 1;
        if (fm->scroll_offset > fm->entry_count - vis)
            fm->scroll_offset = fm->entry_count - vis;
        if (fm->scroll_offset < 0) fm->scroll_offset = 0;

        for (int i = 0; i < vis; i++) {
            int idx = fm->scroll_offset + i;
            int ry = y + i * FM_ROW_H;
            if (ry + FM_ROW_H > cy + ch - FM_STATUS_H) break;

            if (idx >= fm->entry_count) {
                fb_fill_rect(list_x, ry, list_w, FM_ROW_H, FM_BG);
                continue;
            }
            fm_entry_t *e = &fm->entries[idx];
            int is_cur = (idx == fm->cursor);
            int is_sel = e->selected;
            uint32_t rbg = is_sel ? FM_SEL_BG : (is_cur ? FM_HOVER_BG : FM_BG);
            fb_fill_rect(list_x, ry, list_w, FM_ROW_H, rbg);
            if (is_sel) fb_fill_rect(list_x, ry, 3, FM_ROW_H, FM_ACCENT);

            fb_draw_char(list_x+6, ry+2, fm_type_glyph(e->ftype), fm_type_color(e->ftype), rbg);
            uint32_t nfg = is_sel ? FM_SEL_FG : (e->is_dir ? FM_DIR_FG : FM_FILE_FG);
            fb_draw_string(list_x+FM_NAME_X, ry+3, e->name, nfg, rbg);

            if (fm->view_mode == VIEW_DETAIL) {
                int tw = list_w - preview_w;
                int tx = list_x + tw - 260;
                int szx = list_x + tw - 160;
                int dtx = list_x + tw - 70;
                if (tx < list_x+80) tx = list_x+80;
                if (szx < tx+50) szx = tx+50;
                fb_draw_string(tx, ry+3, fm_type_label(e->ftype), FM_SIZE_FG, rbg);
                if (!e->is_dir) {
                    char sb[24]; itoa_size(e->size, sb);
                    fb_draw_string(szx, ry+3, sb, FM_SIZE_FG, rbg);
                } else {
                    fb_draw_string(szx, ry+3, "<DIR>", FM_DIR_FG, rbg);
                }
                if (e->mtime > 0) {
                    char tb[16]; itoa_simple((int)e->mtime, tb); strcat(tb, "s");
                    fb_draw_string(dtx, ry+3, tb, FM_SIZE_FG, rbg);
                }
            } else {
                int szx = list_x + list_w - preview_w - 80;
                if (szx < list_x+80) szx = list_x+80;
                if (!e->is_dir) {
                    char sb[24]; itoa_size(e->size, sb);
                    fb_draw_string(szx, ry+3, sb, FM_SIZE_FG, rbg);
                } else {
                    fb_draw_string(szx, ry+3, "<DIR>", FM_DIR_FG, rbg);
                }
            }
            fb_draw_hline(list_x, ry+FM_ROW_H-1, list_w, FB_RGB(35,35,35));
        }
        int bot = y + vis * FM_ROW_H;
        if (bot < cy + ch - FM_STATUS_H)
            fb_fill_rect(list_x, bot, list_w, cy+ch-FM_STATUS_H-bot, FM_BG);


        if (fm->entry_count > vis) {
            int sbx = list_x + list_w - 6;
            fb_fill_rect(sbx, y, 6, list_h, FB_RGB(30,30,30));
            int th = (vis * list_h) / fm->entry_count;
            if (th < 10) th = 10;
            int denom = fm->entry_count - vis;
            if (denom < 1) denom = 1;
            int ty2 = y + (fm->scroll_offset * (list_h - th)) / denom;
            fb_fill_rect(sbx, ty2, 6, th, FB_RGB(80,80,80));
        }
    }

    else if (fm->view_mode == VIEW_ICON) {
        int list_h = ch - (y - cy) - FM_STATUS_H;
        fb_fill_rect(list_x, y, list_w, list_h, FM_BG);
        int cols = (list_w - 8) / FM_ICON_GRID_W;
        if (cols < 1) cols = 1;
        int ix = list_x + 8, iy = y + 4;
        for (int i = 0; i < fm->entry_count; i++) {
            if (iy + FM_ICON_GRID_H > cy + ch - FM_STATUS_H) break;
            fm_entry_t *e = &fm->entries[i];
            int is_cur = (i == fm->cursor), is_sel = e->selected;
            uint32_t ibg = is_sel ? FM_SEL_BG : (is_cur ? FM_HOVER_BG : FM_BG);
            fb_fill_rect(ix, iy, FM_ICON_GRID_W-4, FM_ICON_GRID_H-4, ibg);
            if (is_sel || is_cur)
                fb_draw_rect(ix, iy, FM_ICON_GRID_W-4, FM_ICON_GRID_H-4,
                             is_sel ? FM_ACCENT : FM_DIVIDER);
            fb_draw_char(ix+(FM_ICON_GRID_W-4-8)/2, iy+10,
                         fm_type_glyph(e->ftype), fm_type_color(e->ftype), ibg);
            char trunc[10];
            int nl = strlen(e->name);
            if (nl > 8) { strncpy(trunc, e->name, 7); trunc[7]='.'; trunc[8]='\0'; }
            else strcpy(trunc, e->name);
            int ttx = ix + (FM_ICON_GRID_W-4-fb_text_width(trunc))/2;
            fb_draw_string(ttx, iy+FM_ICON_GRID_H-20, trunc,
                           is_sel ? FM_SEL_FG : FM_LABEL_FG, ibg);
            ix += FM_ICON_GRID_W;
            if ((i+1) % cols == 0) { ix = list_x + 8; iy += FM_ICON_GRID_H; }
        }
    }


    if (fm->show_preview) {
        int px = cx + cw - preview_w;
        int py = cy + FM_TOOLBAR_H + FM_PATH_H;
        int ph = ch - FM_TOOLBAR_H - FM_PATH_H - FM_STATUS_H;
        fb_fill_rect(px, py, preview_w, ph, FM_PREVIEW_BG);
        fb_draw_vline(px, py, ph, FM_DIVIDER);

        if (fm->cursor >= 0 && fm->cursor < fm->entry_count) {
            fm_entry_t *e = &fm->entries[fm->cursor];
            int iy = py + 4;
            fb_draw_string(px+8, iy, e->name, FM_ACCENT, FM_PREVIEW_BG); iy += 14;
            fb_draw_string(px+8, iy, fm_type_label(e->ftype), FM_SIZE_FG, FM_PREVIEW_BG); iy += 14;
            if (!e->is_dir) {
                char sb[24]; itoa_size(e->size, sb);
                fb_draw_string(px+8, iy, sb, FM_SIZE_FG, FM_PREVIEW_BG); iy += 14;
            }
            fb_draw_hline(px+4, iy, preview_w-8, FM_DIVIDER); iy += 6;

            {
                char tmp[32];
                fb_draw_string(px+8, iy, "inode:", FM_SIZE_FG, FM_PREVIEW_BG);
                itoa_simple((int)e->inode, tmp);
                fb_draw_string(px+56, iy, tmp, FM_LABEL_FG, FM_PREVIEW_BG); iy += 13;
                fb_draw_string(px+8, iy, "flags:", FM_SIZE_FG, FM_PREVIEW_BG);
                itoa_simple((int)e->flags, tmp);
                fb_draw_string(px+56, iy, tmp, FM_LABEL_FG, FM_PREVIEW_BG); iy += 13;
                fb_draw_string(px+8, iy, "perms:", FM_SIZE_FG, FM_PREVIEW_BG);
                itoa_simple((int)e->permissions, tmp);
                fb_draw_string(px+56, iy, tmp, FM_LABEL_FG, FM_PREVIEW_BG); iy += 13;
                fb_draw_string(px+8, iy, "mtime:", FM_SIZE_FG, FM_PREVIEW_BG);
                itoa_simple((int)e->mtime, tmp); strcat(tmp, "s");
                fb_draw_string(px+56, iy, tmp, FM_LABEL_FG, FM_PREVIEW_BG); iy += 16;
            }

            if (!e->is_dir && fm->preview_lines > 0 && !fm->preview_hex) {
                fb_draw_hline(px+4, iy, preview_w-8, FM_DIVIDER); iy += 4;
                fb_draw_string(px+8, iy, "Preview:", FM_ACCENT, FM_PREVIEW_BG); iy += 14;
                for (int l = 0; l < fm->preview_lines && iy+12 < py+ph; l++) {
                    fb_draw_string(px+8, iy, &fm->preview_buf[l*80], FM_LABEL_FG, FM_PREVIEW_BG);
                    iy += 11;
                }
            }

            if (fm->thumb_valid && fm->thumb_pixels && fm->thumb_w > 0 && fm->thumb_h > 0) {
                fb_draw_hline(px+4, iy, preview_w-8, FM_DIVIDER); iy += 6;

                int tx = px + (preview_w - fm->thumb_w) / 2;

                fb_draw_rect(tx-1, iy-1, fm->thumb_w+2, fm->thumb_h+2, FM_DIVIDER);

                framebuffer_t *fb = fb_get_info();
                if (fb && fb->back_buffer) {
                    uint32_t stride = fb->pitch >> 2;
                    for (int row = 0; row < fm->thumb_h; row++) {
                        int dy = iy + row;
                        if (dy < 0 || dy >= (int)fb->height) continue;
                        if (dy >= py + ph - 4) break;
                        uint32_t *dst = &fb->back_buffer[dy * stride + tx];
                        uint32_t *src = &fm->thumb_pixels[row * fm->thumb_w];
                        for (int col = 0; col < fm->thumb_w; col++) {
                            int dx = tx + col;
                            if (dx >= 0 && dx < (int)fb->width)
                                dst[col] = src[col];
                        }
                    }
                    fb_dirty_mark(tx, iy, fm->thumb_w, fm->thumb_h);
                }
                iy += fm->thumb_h + 6;
            }

            if (!e->is_dir && fm->preview_hex && fm->hex_len > 0) {
                fb_draw_hline(px+4, iy, preview_w-8, FM_DIVIDER); iy += 4;
                fb_draw_string(px+8, iy, "Hex:", FM_ACCENT, FM_PREVIEW_BG); iy += 14;
                static const char hx[] = "0123456789ABCDEF";
                for (int off = 0; off < fm->hex_len && iy+12 < py+ph; off += 8) {
                    char line[64]; int lp = 0;
                    line[lp++] = hx[(off>>4)&0xF]; line[lp++] = hx[off&0xF];
                    line[lp++] = ':'; line[lp++] = ' ';
                    for (int b = 0; b < 8 && off+b < fm->hex_len; b++) {
                        uint8_t v = fm->hex_buf[off+b];
                        line[lp++] = hx[(v>>4)&0xF]; line[lp++] = hx[v&0xF]; line[lp++] = ' ';
                    }
                    line[lp++] = ' ';
                    for (int b = 0; b < 8 && off+b < fm->hex_len; b++) {
                        uint8_t v = fm->hex_buf[off+b];
                        line[lp++] = (v>=0x20 && v<0x7F) ? v : '.';
                    }
                    line[lp] = '\0';
                    fb_draw_string(px+8, iy, line, FM_LABEL_FG, FM_PREVIEW_BG);
                    iy += 11;
                }
            }
        } else {
            fb_draw_string(px+8, py+20, "No selection", FM_SIZE_FG, FM_PREVIEW_BG);
        }
    }


    {
        int sy = cy + ch - FM_STATUS_H;
        fb_fill_rect(cx, sy, cw, FM_STATUS_H, FM_STATUS_BG);
        fb_draw_hline(cx, sy, cw, FM_DIVIDER);
        char sbuf[128] = ""; char tmp[16];
        itoa_simple(fm->entry_count, tmp); strcat(sbuf, tmp); strcat(sbuf, " items");
        if (fm->multi_sel_count > 0) {
            strcat(sbuf, " | ");
            itoa_simple(fm->multi_sel_count, tmp); strcat(sbuf, tmp); strcat(sbuf, " sel");
            uint32_t total = 0;
            for (int i = 0; i < fm->entry_count; i++)
                if (fm->entries[i].selected) total += fm->entries[i].size;
            char sb[24]; itoa_size(total, sb);
            strcat(sbuf, " ("); strcat(sbuf, sb); strcat(sbuf, ")");
        }
        if (fm->clip_count > 0) {
            strcat(sbuf, " | Clip:");
            itoa_simple(fm->clip_count, tmp); strcat(sbuf, tmp);
            strcat(sbuf, fm->clip_op==CLIP_CUT ? " cut" : " cp");
        }
        fb_draw_string(cx+8, sy+4, sbuf, FM_STATUS_FG, FM_STATUS_BG);
        if (fm->show_devmode) {
            char db[80] = "rd:"; itoa_simple(fm->dev_readdir_calls, tmp); strcat(db, tmp);
            strcat(db, " fd:"); itoa_simple(fm->dev_finddir_calls, tmp); strcat(db, tmp);
            strcat(db, " r:"); itoa_simple(fm->dev_read_calls, tmp); strcat(db, tmp);
            strcat(db, " b:"); itoa_simple(fm->dev_read_bytes, tmp); strcat(db, tmp);
            int dx = cx + cw - fb_text_width(db) - 8;
            fb_draw_string(dx, sy+4, db, FM_ACCENT, FM_STATUS_BG);
        }
    }


    if (fm->ctx_active) {
        static const char *cl[CTX_COUNT] = {
            "Open", "Rename  F2", "Copy   C-c", "Cut    C-x",
            "Paste  C-v", "Delete  Del", "Duplicate",
            "New File", "New Folder", "Properties"
        };
        int mw = 140, mh = CTX_COUNT * 20 + 4;
        int mx2 = fm->ctx_x + cx, my2 = fm->ctx_y + cy;
        if (mx2 + mw > cx + cw) mx2 = cx + cw - mw;
        if (my2 + mh > cy + ch) my2 = cy + ch - mh;
        fb_fill_rect(mx2+2, my2+2, mw, mh, FB_RGB(5,5,5));
        fb_fill_rect(mx2, my2, mw, mh, FM_CTX_BG);
        fb_draw_rect(mx2, my2, mw, mh, FM_CTX_BORDER);
        for (int i = 0; i < CTX_COUNT; i++) {
            int iy2 = my2 + 2 + i*20;
            uint32_t ibg = (i==fm->ctx_hover) ? FM_CTX_HOVER : FM_CTX_BG;
            fb_fill_rect(mx2+1, iy2, mw-2, 20, ibg);
            uint32_t ifg = (i==CTX_DELETE) ? FM_DEL_FG : FM_CTX_FG;
            fb_draw_string(mx2+10, iy2+3, cl[i], ifg, ibg);
            if (i==CTX_PASTE || i==CTX_DUPLICATE)
                fb_draw_hline(mx2+4, iy2+19, mw-8, FM_DIVIDER);
        }
    }


    if (fm->dialog != DIALOG_NONE && fm->dialog != DIALOG_GOTO_PATH) {
        int dw = 280, dh = 80;
        int dx = cx + (cw-dw)/2, dy = cy + (ch-dh)/2;
        fb_fill_rect(dx+3, dy+3, dw, dh, FB_RGB(5,5,5));
        fb_fill_rect(dx, dy, dw, dh, FM_DIALOG_BG);
        fb_draw_rect(dx, dy, dw, dh, FM_DIALOG_BORDER);
        const char *title = "";
        switch (fm->dialog) {
        case DIALOG_CONFIRM_DEL: title = "Confirm Delete"; break;
        case DIALOG_RENAME:      title = "Rename"; break;
        case DIALOG_CREATE_FILE: title = "New File"; break;
        case DIALOG_CREATE_DIR:  title = "New Folder"; break;
        }
        fb_draw_string(dx+12, dy+8, title, FM_ACCENT, FM_DIALOG_BG);
        if (fm->dialog == DIALOG_CONFIRM_DEL) {
            fb_draw_string(dx+12, dy+28, "Enter=confirm  Esc=cancel", FM_LABEL_FG, FM_DIALOG_BG);
            if (fm->dialog_target >= 0 && fm->dialog_target < fm->entry_count)
                fb_draw_string(dx+12, dy+48, fm->entries[fm->dialog_target].name, FM_DEL_FG, FM_DIALOG_BG);
        } else {
            fb_fill_rect(dx+12, dy+30, dw-24, 18, FM_PATH_EDIT_BG);
            fb_draw_rect(dx+12, dy+30, dw-24, 18, FM_ACCENT);
            fb_draw_string(dx+16, dy+33, fm->dialog_buf, FM_PATH_FG, FM_PATH_EDIT_BG);
            fb_fill_rect(dx+16 +
                         fb_text_width_n(fm->dialog_buf, fm->dialog_cursor),
                         dy+32, 1, 14, FM_ACCENT);
            fb_draw_string(dx+12, dy+56, "Enter=OK  Esc=Cancel", FM_SIZE_FG, FM_DIALOG_BG);
        }
    }
}


static void fm_key(int win_id, key_event_t *ev)
{
    gui_window_t *w = gui_get_window(win_id);
    if (!w || !w->userdata) return;
    fm_state_t *fm = (fm_state_t *)w->userdata;
    int ch_val = gui_win_content_h(win_id);


    if (fm->dialog != DIALOG_NONE) {
        if (ev->ascii == 0x1B) { fm->dialog = DIALOG_NONE; gui_invalidate(win_id); return; }
        if (fm->dialog == DIALOG_CONFIRM_DEL) {
            if (ev->ascii == '\n') {
                if (fm->multi_sel_count > 0) fm_do_batch_delete(fm);
                else fm_do_delete(fm, fm->dialog_target);
                fm->dialog = DIALOG_NONE;
            }
            gui_invalidate(win_id); return;
        }
        if (ev->ascii == '\n') {
            switch (fm->dialog) {
            case DIALOG_RENAME:      fm_do_rename(fm, fm->dialog_target, fm->dialog_buf); break;
            case DIALOG_CREATE_FILE: fm_do_create_file(fm, fm->dialog_buf); break;
            case DIALOG_CREATE_DIR:  fm_do_create_dir(fm, fm->dialog_buf); break;
            case DIALOG_GOTO_PATH:   fm_navigate_to(fm, fm->dialog_buf); break;
            }
            fm->dialog = DIALOG_NONE;
            gui_invalidate(win_id); return;
        }
        if (ev->ascii == '\b') {
            if (fm->dialog_cursor > 0) {
                fm->dialog_cursor--;
                int len = strlen(fm->dialog_buf);
                for (int i = fm->dialog_cursor; i < len; i++)
                    fm->dialog_buf[i] = fm->dialog_buf[i+1];
            }
            gui_invalidate(win_id); return;
        }
        if (ev->ascii >= 0x20 && ev->ascii < 0x7F && fm->dialog_cursor < 126) {
            int len = strlen(fm->dialog_buf);
            for (int i = len+1; i > fm->dialog_cursor; i--)
                fm->dialog_buf[i] = fm->dialog_buf[i-1];
            fm->dialog_buf[fm->dialog_cursor++] = ev->ascii;
            gui_invalidate(win_id); return;
        }
        return;
    }


    if (fm->search_active && !ev->extended) {
        if (ev->ascii == 0x1B) {
            fm->search_active = 0; fm->search_buf[0] = '\0';
            gui_invalidate(win_id); return;
        }
        if (ev->ascii == '\b') {
            int len = strlen(fm->search_buf);
            if (len > 0) fm->search_buf[len-1] = '\0';
            gui_invalidate(win_id); return;
        }
        if (ev->ascii == '\n') {

            for (int i = 0; i < fm->entry_count; i++) {
                if (str_contains_ci(fm->entries[i].name, fm->search_buf)) {
                    fm->cursor = i; fm_ensure_visible(fm, ch_val); break;
                }
            }
            fm->search_active = 0;
            gui_invalidate(win_id); return;
        }
        if (ev->ascii >= 0x20 && ev->ascii < 0x7F && (int)strlen(fm->search_buf) < FM_SEARCH_MAX-1) {
            int len = strlen(fm->search_buf);
            fm->search_buf[len] = ev->ascii; fm->search_buf[len+1] = '\0';
            gui_invalidate(win_id); return;
        }
        return;
    }


    if (fm->ctx_active) { fm->ctx_active = 0; gui_invalidate(win_id); return; }


    if (ev->extended) {
        switch (ev->scancode) {
        case 0x48:
            if (fm->cursor > 0) fm->cursor--;
            else if (fm->entry_count > 0) fm->cursor = 0;
            if (!(ev->modifiers & KEY_MOD_SHIFT)) fm_clear_sel(fm);
            else if (fm->cursor >= 0) fm_toggle_sel(fm, fm->cursor);
            fm_ensure_visible(fm, ch_val);
            if (fm->show_preview) fm_update_preview(fm);
            gui_invalidate(win_id); return;
        case 0x50:
            if (fm->cursor < fm->entry_count-1) fm->cursor++;
            else if (fm->entry_count > 0) fm->cursor = fm->entry_count-1;
            if (!(ev->modifiers & KEY_MOD_SHIFT)) fm_clear_sel(fm);
            else if (fm->cursor >= 0) fm_toggle_sel(fm, fm->cursor);
            fm_ensure_visible(fm, ch_val);
            if (fm->show_preview) fm_update_preview(fm);
            gui_invalidate(win_id); return;
        case 0x49:
            fm->scroll_offset -= 10;
            if (fm->scroll_offset < 0) fm->scroll_offset = 0;
            gui_invalidate(win_id); return;
        case 0x51:
            fm->scroll_offset += 10;
            gui_invalidate(win_id); return;
        case 0x47:
            fm->cursor = 0; fm->scroll_offset = 0;
            fm_clear_sel(fm);
            if (fm->show_preview) fm_update_preview(fm);
            gui_invalidate(win_id); return;
        case 0x4F:
            fm->cursor = fm->entry_count - 1;
            fm_ensure_visible(fm, ch_val);
            fm_clear_sel(fm);
            if (fm->show_preview) fm_update_preview(fm);
            gui_invalidate(win_id); return;
        case 0x53:
            if (fm->cursor >= 0) {
                fm->dialog = DIALOG_CONFIRM_DEL;
                fm->dialog_target = fm->cursor;
                gui_invalidate(win_id);
            }
            return;
        case 0x3C:
            if (fm->cursor >= 0 && fm->cursor < fm->entry_count) {
                fm->dialog = DIALOG_RENAME;
                fm->dialog_target = fm->cursor;
                strcpy(fm->dialog_buf, fm->entries[fm->cursor].name);
                fm->dialog_cursor = strlen(fm->dialog_buf);
                gui_invalidate(win_id);
            }
            return;
        }
        return;
    }


    if (ev->ascii == '\n' && fm->cursor >= 0 && fm->cursor < fm->entry_count) {
        if (fm->entries[fm->cursor].is_dir) {
            fm_navigate_child(fm, fm->entries[fm->cursor].name);
            gui_invalidate(win_id);
        }
        return;
    }


    if (ev->ascii == '\b') { fm_navigate_up(fm); gui_invalidate(win_id); return; }


    if (ev->modifiers & KEY_MOD_CTRL) {
        switch (ev->ascii) {
        case 'c': case 'C': fm_do_copy_to_clip(fm, CLIP_COPY); gui_invalidate(win_id); return;
        case 'x': case 'X': fm_do_copy_to_clip(fm, CLIP_CUT); gui_invalidate(win_id); return;
        case 'v': case 'V': fm_do_paste(fm); gui_invalidate(win_id); return;
        case 'a': case 'A':
            for (int i = 0; i < fm->entry_count; i++) fm->entries[i].selected = 1;
            fm->multi_sel_count = fm->entry_count;
            gui_invalidate(win_id); return;
        case 'l': case 'L':
            fm->dialog = DIALOG_GOTO_PATH;
            strcpy(fm->dialog_buf, fm->path);
            fm->dialog_cursor = strlen(fm->dialog_buf);
            gui_invalidate(win_id); return;
        case 'f': case 'F':
            fm->search_active = 1; fm->search_buf[0] = '\0';
            gui_invalidate(win_id); return;
        case 'h': case 'H':
            fm->show_hidden = !fm->show_hidden; fm_refresh(fm);
            gui_invalidate(win_id); return;
        case 'n': case 'N':
            fm->dialog = DIALOG_CREATE_FILE;
            fm->dialog_buf[0] = '\0'; fm->dialog_cursor = 0;
            gui_invalidate(win_id); return;
        case 'd': case 'D':
            if (fm->cursor >= 0) {
                fm->dialog = DIALOG_CONFIRM_DEL;
                fm->dialog_target = fm->cursor;
                gui_invalidate(win_id);
            }
            return;
        }
    }


    if (ev->ascii == ' ' && fm->cursor >= 0) {
        fm_toggle_sel(fm, fm->cursor);
        gui_invalidate(win_id);
        return;
    }
}


static void fm_mouse(int win_id, int type, int mx, int my, int btn)
{
    gui_window_t *w = gui_get_window(win_id);
    if (!w || !w->userdata) return;
    fm_state_t *fm = (fm_state_t *)w->userdata;
    int cw = gui_win_content_w(win_id);
    int sidebar_w = fm->show_sidebar ? FM_SIDEBAR_W : 0;
    int preview_w = fm->show_preview ? FM_PREVIEW_W : 0;
    (void)cw; (void)preview_w;


    if (type == MOUSE_EVENT_SCROLL) {
        if (btn > 0) { fm->scroll_offset -= 3; if (fm->scroll_offset < 0) fm->scroll_offset = 0; }
        else if (btn < 0) fm->scroll_offset += 3;
        gui_invalidate(win_id); return;
    }


    if (fm->ctx_active) {
        if (type == MOUSE_EVENT_PRESS && btn == MOUSE_BUTTON_LEFT) {
            int mh = CTX_COUNT * 20 + 4;
            int my2 = my - fm->ctx_y;
            if (my2 >= 2 && my2 < mh - 2) {
                int item = (my2 - 2) / 20;
                if (item >= 0 && item < CTX_COUNT) {
                    fm->ctx_active = 0;
                    switch (item) {
                    case CTX_OPEN:
                        if (fm->ctx_target >= 0 && fm->ctx_target < fm->entry_count &&
                            fm->entries[fm->ctx_target].is_dir)
                            fm_navigate_child(fm, fm->entries[fm->ctx_target].name);
                        break;
                    case CTX_RENAME:
                        if (fm->ctx_target >= 0 && fm->ctx_target < fm->entry_count) {
                            fm->dialog = DIALOG_RENAME;
                            fm->dialog_target = fm->ctx_target;
                            strcpy(fm->dialog_buf, fm->entries[fm->ctx_target].name);
                            fm->dialog_cursor = strlen(fm->dialog_buf);
                        }
                        break;
                    case CTX_COPY: fm_do_copy_to_clip(fm, CLIP_COPY); break;
                    case CTX_CUT:  fm_do_copy_to_clip(fm, CLIP_CUT); break;
                    case CTX_PASTE: fm_do_paste(fm); break;
                    case CTX_DELETE:
                        fm->dialog = DIALOG_CONFIRM_DEL;
                        fm->dialog_target = fm->ctx_target;
                        break;
                    case CTX_DUPLICATE:
                        fm_do_duplicate(fm, fm->ctx_target);
                        break;
                    case CTX_NEW_FILE:
                        fm->dialog = DIALOG_CREATE_FILE;
                        fm->dialog_buf[0] = '\0'; fm->dialog_cursor = 0;
                        break;
                    case CTX_NEW_DIR:
                        fm->dialog = DIALOG_CREATE_DIR;
                        fm->dialog_buf[0] = '\0'; fm->dialog_cursor = 0;
                        break;
                    case CTX_PROPS:
                        fm->show_preview = 1;
                        if (fm->ctx_target >= 0) {
                            fm->cursor = fm->ctx_target;
                            fm_update_preview(fm);
                        }
                        break;
                    }
                    gui_invalidate(win_id); return;
                }
            }
            fm->ctx_active = 0;
            gui_invalidate(win_id); return;
        }
        if (type == MOUSE_EVENT_MOVE) {
            int my2 = my - fm->ctx_y;
            fm->ctx_hover = (my2 >= 2) ? (my2 - 2) / 20 : -1;
            if (fm->ctx_hover >= CTX_COUNT) fm->ctx_hover = -1;
            gui_invalidate(win_id); return;
        }
        return;
    }


    if (type == MOUSE_EVENT_PRESS && btn == MOUSE_BUTTON_RIGHT) {
        fm->ctx_active = 1;
        fm->ctx_x = mx; fm->ctx_y = my;
        fm->ctx_hover = -1;

        int list_y = FM_TOOLBAR_H + FM_PATH_H + FM_COLHDR_H;
        if (my >= list_y && mx >= sidebar_w) {
            int row = (my - list_y) / FM_ROW_H;
            int idx = fm->scroll_offset + row;
            if (idx >= 0 && idx < fm->entry_count) {
                fm->ctx_target = idx;
                fm->cursor = idx;
            } else {
                fm->ctx_target = -1;
            }
        } else {
            fm->ctx_target = fm->cursor;
        }
        gui_invalidate(win_id); return;
    }


    fm->hover_btn = 0;
    if (my >= 4 && my < 26) {
        int bx = 4;
        if (mx >= bx && mx < bx+22) { fm->hover_btn = 1; } bx += 24;
        if (mx >= bx && mx < bx+22) { fm->hover_btn = 2; } bx += 24;
        if (mx >= bx && mx < bx+28) { fm->hover_btn = 3; } bx += 30;
        if (mx >= bx && mx < bx+22) { fm->hover_btn = 4; } bx += 26;
        if (mx >= bx && mx < bx+32) { fm->hover_btn = 5; } bx += 34;
        if (mx >= bx && mx < bx+32) { fm->hover_btn = 6; } bx += 34;
        if (mx >= bx && mx < bx+36) { fm->hover_btn = 7; } bx += 38;
        if (mx >= bx && mx < bx+36) { fm->hover_btn = 8; } bx += 40;
        if (mx >= bx && mx < bx+30) { fm->hover_btn = 9; } bx += 32;
        if (mx >= bx && mx < bx+22) { fm->hover_btn = 10; } bx += 24;
        if (mx >= bx && mx < bx+22) { fm->hover_btn = 11; }

        int rx = cw - 4;
        if (mx >= rx-28 && mx < rx) fm->hover_btn = 14;
        rx -= 30; if (mx >= rx-28 && mx < rx) fm->hover_btn = 13;
        rx -= 30; if (mx >= rx-28 && mx < rx) fm->hover_btn = 12;
    }


    fm->fav_hover = -1;
    if (fm->show_sidebar && mx < sidebar_w) {
        int fy = FM_TOOLBAR_H + FM_PATH_H + 22;
        for (int i = 0; i < fm->fav_count; i++) {
            if (my >= fy && my < fy + 16) {
                fm->fav_hover = i;
                if (type == MOUSE_EVENT_PRESS && btn == MOUSE_BUTTON_LEFT) {
                    fm_navigate_to(fm, fm->favs[i].path);
                    gui_invalidate(win_id); return;
                }
            }
            fy += 16;
        }
    }

    if (type == MOUSE_EVENT_PRESS && btn == MOUSE_BUTTON_LEFT) {

        if (my >= 4 && my < 26) {
            switch (fm->hover_btn) {
            case 1: fm_history_back(fm); break;
            case 2: fm_history_forward(fm); break;
            case 3: fm_navigate_up(fm); break;
            case 4: fm_navigate_to(fm, "/"); break;
            case 5: fm->dialog = DIALOG_CREATE_FILE; fm->dialog_buf[0]='\0'; fm->dialog_cursor=0; break;
            case 6: fm->dialog = DIALOG_CREATE_DIR; fm->dialog_buf[0]='\0'; fm->dialog_cursor=0; break;
            case 7:
                if (fm->cursor >= 0 && fm->cursor < fm->entry_count) {
                    fm->dialog = DIALOG_RENAME; fm->dialog_target = fm->cursor;
                    strcpy(fm->dialog_buf, fm->entries[fm->cursor].name);
                    fm->dialog_cursor = strlen(fm->dialog_buf);
                }
                break;
            case 8:
                if (fm->cursor >= 0) {
                    fm->dialog = DIALOG_CONFIRM_DEL; fm->dialog_target = fm->cursor;
                }
                break;
            case 9:
                fm->view_mode = (fm->view_mode + 1) % 3; break;
            case 10:
                fm->show_preview = !fm->show_preview;
                if (fm->show_preview) fm_update_preview(fm);
                break;
            case 11:
                fm->search_active = !fm->search_active;
                if (fm->search_active) fm->search_buf[0] = '\0';
                break;
            case 12: fm->show_sidebar = !fm->show_sidebar; break;
            case 13: fm->show_hidden = !fm->show_hidden; fm_refresh(fm); break;
            case 14: fm->show_devmode = !fm->show_devmode; break;
            }
            gui_invalidate(win_id); return;
        }


        int col_y = FM_TOOLBAR_H + FM_PATH_H;
        if (my >= col_y && my < col_y + FM_COLHDR_H && mx >= sidebar_w) {
            int rel = mx - sidebar_w;
            if (rel < 120) {
                if (fm->sort_mode == SORT_NAME) fm->sort_asc = !fm->sort_asc;
                else { fm->sort_mode = SORT_NAME; fm->sort_asc = 1; }
            } else {
                if (fm->sort_mode == SORT_SIZE) fm->sort_asc = !fm->sort_asc;
                else { fm->sort_mode = SORT_SIZE; fm->sort_asc = 1; }
            }
            fm_sort(fm);
            gui_invalidate(win_id); return;
        }


        int list_y = FM_TOOLBAR_H + FM_PATH_H + FM_COLHDR_H;
        if (my >= list_y && mx >= sidebar_w) {
            int row = (my - list_y) / FM_ROW_H;
            int idx = fm->scroll_offset + row;
            if (idx >= 0 && idx < fm->entry_count) {
                if (idx == fm->cursor) {

                    if (fm->entries[idx].is_dir) {
                        fm_navigate_child(fm, fm->entries[idx].name);
                        gui_invalidate(win_id); return;
                    } else {

                        fm_launch_file(fm, idx);
                        gui_invalidate(win_id); return;
                    }
                }
                fm->cursor = idx;
                fm_clear_sel(fm);
                if (fm->show_preview) fm_update_preview(fm);
            } else {
                fm->cursor = -1;
                fm_clear_sel(fm);
            }
            gui_invalidate(win_id); return;
        }
    }

    gui_invalidate(win_id);
}


static void fm_destroy(int win_id)
{
    gui_window_t *w = gui_get_window(win_id);
    if (w && w->userdata) {
        fm_state_t *fm = (fm_state_t *)w->userdata;
        if (fm->thumb_pixels) {
            kfree(fm->thumb_pixels);
            fm->thumb_pixels = NULL;
        }
    }
}

int gui_filemanager_create(void)
{
    return gui_filemanager_create_at("/");
}

int gui_filemanager_create_at(const char *path)
{
    int win_id = gui_create_window("File Manager", 120, 50, 560, 420,
                                    WIN_FLAG_CLOSABLE | WIN_FLAG_RESIZABLE);
    if (win_id < 0) return -1;

    fm_state_t *fm = (fm_state_t *)kmalloc(sizeof(fm_state_t));
    if (!fm) { gui_destroy_window(win_id); return -1; }
    memset(fm, 0, sizeof(fm_state_t));
    fm->win_id = win_id;
    fm->cursor = -1;
    fm->ctx_hover = -1;
    fm->fav_hover = -1;
    fm->sort_asc = 1;
    fm->view_mode = VIEW_DETAIL;
    fm->show_sidebar = 1;
    if (path && path[0] == '/' && vfs_lookup(path))
        strncpy(fm->path, path, FM_MAX_PATH - 1);
    else
        strcpy(fm->path, "/");
    fm->path[FM_MAX_PATH - 1] = '\0';

    fm_init_favs(fm);

    gui_window_t *gw = gui_get_window(win_id);
    gw->userdata = fm;

    gui_set_paint_callback(win_id, fm_paint);
    gui_set_key_callback(win_id, fm_key);
    gui_set_mouse_callback(win_id, fm_mouse);
    gw->on_destroy = fm_destroy;

    fm_refresh(fm);
    fm_history_push(fm);
    return win_id;
}
