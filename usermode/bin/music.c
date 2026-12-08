/* ZurichOS Music Player
 *
 * Streams WAV files through the kernel's u8 mono audio ring (AC'97) and
 * draws a 16-band spectrum from the audible part of the stream.
 */

#include "../lib/libc/stdio.h"
#include "../lib/libc/stdlib.h"
#include "../lib/libc/string.h"
#include "../lib/libc/unistd.h"
#include "../lib/libc/syscall.h"

#define WIN_W        640
#define WIN_H        400
#define MAX_TRACKS   64
#define PATH_LEN     192
#define NAME_LEN     96
#define HIST_SIZE    (512 * 1024)
#define SCOPE_SAMPLES 1024

#define C_BG        0xFF101218u
#define C_PANEL     0xFF171B24u
#define C_PANEL2    0xFF1F2430u
#define C_EDGE      0xFF323A4Au
#define C_SEL       0xFF2A3244u
#define C_TEXT      0xFFE6EDF7u
#define C_DIM       0xFF8793A8u
#define C_FAINT     0xFF5C6578u
#define C_ACCENT    0xFF5AA9FFu
#define C_GREEN     0xFF4ADE80u
#define C_RED       0xFFE5484Du

typedef struct {
    char path[PATH_LEN];
    char name[NAME_LEN];
} track_t;

static track_t tracks[MAX_TRACKS];
static int track_count;
static int selected;
static int current = -1;
static int scroll;

static char status[128];

static int g_begin(int win)
{
    return _syscall1(SYS_GUI_WIN_BEGIN, win);
}

static int g_end(int win)
{
    return _syscall1(SYS_GUI_WIN_END, win);
}

static int g_fill(int win, int x, int y, int w, int h, uint32_t color)
{
    return _syscall5(SYS_GUI_WIN_FILL, win,
                     (x & 0xFFFF) | (y << 16),
                     (w & 0xFFFF) | (h << 16), color, 0);
}

static int g_text(int win, int x, int y, const char *s,
                  uint32_t fg, uint32_t bg)
{
    return _syscall5(SYS_GUI_WIN_TEXT, win,
                     (x & 0xFFFF) | (y << 16), (int)s, fg, bg);
}

static void copy_trunc(char *dst, const char *src, int max)
{
    int i = 0;
    if (max < 1) return;
    while (src[i] && i < max - 1) {
        dst[i] = src[i];
        i++;
    }
    dst[i] = '\0';
}

static int is_wav(const char *name)
{
    int n = (int)strlen(name);
    if (n < 4 || name[n - 4] != '.') return 0;
    char a = name[n - 3] | 0x20;
    char b = name[n - 2] | 0x20;
    char c = name[n - 1] | 0x20;
    return a == 'w' && b == 'a' && c == 'v';
}

static void fmt_time(uint32_t ms, char *out)
{
    uint32_t sec = ms / 1000;
    uint32_t m = sec / 60;
    uint32_t s = sec % 60;
    sprintf(out, "%u:%u%u", m, s / 10, s % 10);
}

static void add_track(const char *dir, const char *name)
{
    if (track_count >= MAX_TRACKS || !is_wav(name)) return;

    char path[PATH_LEN];
    int n = 0;
    while (*dir && n < PATH_LEN - 2) path[n++] = *dir++;
    if (n > 0 && path[n - 1] != '/') path[n++] = '/';
    int j = 0;
    while (name[j] && n < PATH_LEN - 1) path[n++] = name[j++];
    path[n] = '\0';

    for (int i = 0; i < track_count; i++)
        if (strcmp(tracks[i].path, path) == 0) return;

    strcpy(tracks[track_count].path, path);
    copy_trunc(tracks[track_count].name, name, NAME_LEN);
    track_count++;
}

static void scan_dir(const char *dir)
{
    static unsigned char dbuf[4096];
    int bytes = getdents(dir, dbuf, sizeof(dbuf));
    if (bytes <= 0) return;

    int pos = 0;
    while (pos + 7 < bytes) {
        unsigned short reclen = *(unsigned short *)(dbuf + pos + 4);
        unsigned char type = dbuf[pos + 6];
        const char *name = (const char *)(dbuf + pos + 7);
        if (reclen == 0 || pos + reclen > bytes) break;
        if (type != 4)
            add_track(dir, name);
        pos += reclen;
    }
}

static void scan_tracks(void)
{
    track_count = 0;
    scan_dir("/MUSIC");
    scan_dir("/music");
    scan_dir("/disks/hda/MUSIC");
    scan_dir("/disks/hdb/MUSIC");
    scan_dir("/disks/hda");
    scan_dir("/disks/hdb");
    scan_dir("/media");
    scan_dir("/");
    selected = 0;
    scroll = 0;
    current = -1;
    if (track_count == 0) {
        strcpy(status, "No WAV files found. Put .wav files in /MUSIC.");
    } else {
        status[0] = '\0';
    }
}

static int wav_fd = -1;
static int wav_ok;
static uint32_t wav_rate;
static uint16_t wav_channels;
static uint16_t wav_bits;
static uint16_t wav_block;
static uint32_t wav_data_off;
static uint32_t wav_data_size;
static uint32_t wav_total_frames;
static uint32_t wav_duration_ms;
static uint32_t wav_pos;
static int wav_eof;

static int read_exact(int fd, void *buf, unsigned len)
{
    unsigned char *p = (unsigned char *)buf;
    unsigned off = 0;
    while (off < len) {
        int n = read(fd, p + off, len - off);
        if (n <= 0) break;
        off += (unsigned)n;
    }
    return (int)off;
}

static uint16_t rd16(const unsigned char *p)
{
    return (uint16_t)(p[0] | (p[1] << 8));
}

static uint32_t rd32(const unsigned char *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int load_wav(const char *path)
{
    int fd = open(path, 0);
    if (fd < 0) return -1;

    int file_size = (int)lseek(fd, 0, SEEK_END);
    if (file_size < 44) {
        close(fd);
        return -1;
    }
    lseek(fd, 0, SEEK_SET);

    unsigned char riff[12];
    if (read_exact(fd, riff, 12) != 12 ||
        riff[0] != 'R' || riff[1] != 'I' || riff[2] != 'F' ||
        riff[3] != 'F' || riff[8] != 'W' || riff[9] != 'A' ||
        riff[10] != 'V' || riff[11] != 'E') {
        close(fd);
        return -1;
    }

    int fmt_found = 0, data_found = 0;
    uint16_t format = 0;
    uint32_t data_off = 0, data_size = 0;
    int pos = 12;

    while (pos + 8 <= file_size) {
        unsigned char hdr[8];
        if (read_exact(fd, hdr, 8) != 8) break;
        uint32_t size = rd32(hdr + 4);
        pos += 8;

        if (hdr[0] == 'f' && hdr[1] == 'm' && hdr[2] == 't' &&
            hdr[3] == ' ') {
            unsigned char f[16];
            if (size < 16 || read_exact(fd, f, 16) != 16) break;
            format = rd16(f + 0);
            wav_channels = rd16(f + 2);
            wav_rate = rd32(f + 4);
            wav_block = rd16(f + 12);
            wav_bits = rd16(f + 14);
            fmt_found = 1;
            int rest = (int)size - 16;
            if (rest > 0) lseek(fd, rest, SEEK_CUR);
            if (size & 1) lseek(fd, 1, SEEK_CUR);
            pos += (int)size + (int)(size & 1);
        } else if (hdr[0] == 'd' && hdr[1] == 'a' && hdr[2] == 't' &&
                   hdr[3] == 'a') {
            data_off = (uint32_t)pos;
            data_size = size;
            if (data_size == 0xFFFFFFFFu ||
                data_off + data_size > (uint32_t)file_size)
                data_size = (uint32_t)file_size - data_off;
            data_found = 1;
            break;
        } else {
            lseek(fd, (int)(size + (size & 1)), SEEK_CUR);
            pos += (int)(size + (size & 1));
        }
    }

    if (!fmt_found || !data_found || format != 1 ||
        (wav_bits != 8 && wav_bits != 16) ||
        wav_channels < 1 || wav_channels > 8 ||
        wav_rate < 4000 || wav_rate > 48000) {
        close(fd);
        return -1;
    }

    if (wav_block == 0)
        wav_block = (uint16_t)(wav_channels * (wav_bits / 8));
    if (wav_block == 0) {
        close(fd);
        return -1;
    }

    wav_total_frames = data_size / wav_block;
    wav_duration_ms = (uint32_t)(((uint64_t)wav_total_frames * 1000) /
                                 wav_rate);
    wav_data_off = data_off;
    wav_data_size = data_size;
    wav_pos = 0;
    wav_eof = 0;
    wav_fd = fd;
    wav_ok = 1;
    lseek(fd, (int)data_off, SEEK_SET);
    return 0;
}

static void close_wav(void)
{
    if (wav_fd >= 0) close(wav_fd);
    wav_fd = -1;
    wav_ok = 0;
}

static uint8_t rawbuf[65536];
static uint8_t convbuf[8192];

static unsigned wav_read_convert(uint8_t *out, unsigned max_frames)
{
    if (!wav_ok || wav_eof) return 0;
    if (wav_pos >= wav_total_frames) {
        wav_eof = 1;
        return 0;
    }

    unsigned remaining = wav_total_frames - wav_pos;
    if (max_frames > remaining) max_frames = remaining;
    if (max_frames > 8192) max_frames = 8192;
    unsigned want_bytes = max_frames * wav_block;
    if (want_bytes > sizeof(rawbuf)) want_bytes = sizeof(rawbuf);

    int got = read_exact(wav_fd, rawbuf, want_bytes);
    if (got <= 0) {
        wav_eof = 1;
        return 0;
    }

    unsigned frames = (unsigned)got / wav_block;
    if (frames == 0) {
        wav_eof = 1;
        return 0;
    }
    if (frames < max_frames)
        wav_eof = 1;

    unsigned char *p = rawbuf;
    for (unsigned i = 0; i < frames; i++) {
        int sum = 0;
        for (int ch = 0; ch < wav_channels; ch++) {
            if (wav_bits == 8) {
                sum += *p++;
            } else {
                int16_t s = (int16_t)(p[0] | (p[1] << 8));
                sum += s;
                p += 2;
            }
        }
        int v = sum / wav_channels;
        if (wav_bits == 16)
            v = (v >> 8) + 128;
        if (v < 0) v = 0;
        if (v > 255) v = 255;
        out[i] = (uint8_t)v;
    }

    wav_pos += frames;
    return frames;
}

static uint8_t hist[HIST_SIZE];
static uint32_t hist_total;

static void hist_reset(void)
{
    hist_total = 0;
}

static void hist_add(const uint8_t *p, unsigned n)
{
    for (unsigned i = 0; i < n; i++) {
        hist[hist_total % HIST_SIZE] = p[i];
        hist_total++;
    }
}

static int playing;
static int paused;
static uint32_t start_pos_ms;
static uint32_t play_base_ms;
static uint32_t pause_ms;
static int local_volume = 100;

static void apply_volume(uint8_t *p, unsigned n, int vol)
{
    if (vol >= 100) return;
    for (unsigned i = 0; i < n; i++) {
        int s = ((int)p[i] - 128) * vol / 100;
        int v = 128 + s;
        if (v < 0) v = 0;
        if (v > 255) v = 255;
        p[i] = (uint8_t)v;
    }
}

static void audio_start_at(uint32_t frame)
{
    if (!wav_ok) return;

    _syscall2(SYS_AUDIO_STREAM_START, (int)wav_rate, 0);
    hist_reset();
    wav_pos = frame;
    wav_eof = 0;
    lseek(wav_fd, (int)(wav_data_off + frame * wav_block), SEEK_SET);

    unsigned total = 0;
    while (total < 65536) {
        unsigned want = 65536 - total;
        if (want > 8192) want = 8192;
        unsigned got = wav_read_convert(convbuf, want);
        if (!got) break;
        apply_volume(convbuf, got, local_volume);
        hist_add(convbuf, got);
        _syscall2(SYS_AUDIO_STREAM_FEED, (int)convbuf, (int)got);
        total += got;
    }

    _syscall2(SYS_AUDIO_STREAM_START, (int)wav_rate, 1);
    start_pos_ms = (uint32_t)_syscall0(SYS_AUDIO_STREAM_POS);
    play_base_ms = (uint32_t)((uint64_t)frame * 1000 / wav_rate);
    pause_ms = play_base_ms;
    playing = 1;
    paused = 0;
}

static void audio_stop(void)
{
    _syscall0(SYS_AUDIO_STREAM_STOP);
    playing = 0;
    paused = 0;
    play_base_ms = 0;
    pause_ms = 0;
    if (wav_ok) {
        wav_pos = 0;
        wav_eof = 0;
        lseek(wav_fd, (int)wav_data_off, SEEK_SET);
    }
    hist_reset();
}

static uint32_t current_time_ms(void)
{
    if (!wav_ok) return 0;
    if (paused) return pause_ms;
    if (!playing) return play_base_ms;

    uint32_t pos = (uint32_t)_syscall0(SYS_AUDIO_STREAM_POS);
    int32_t rel = (int32_t)pos - (int32_t)start_pos_ms;
    if (rel < 0) rel = 0;
    uint32_t t = play_base_ms + (uint32_t)rel;
    if (t > wav_duration_ms) t = wav_duration_ms;
    return t;
}

static void feed_audio(void)
{
    if (!playing || paused || !wav_ok || wav_eof) return;

    int space = _syscall0(SYS_AUDIO_STREAM_FREE);
    while (space > 0 && !wav_eof) {
        unsigned want = (unsigned)space;
        if (want > 8192) want = 8192;
        unsigned got = wav_read_convert(convbuf, want);
        if (!got) break;
        apply_volume(convbuf, got, local_volume);
        hist_add(convbuf, got);
        _syscall2(SYS_AUDIO_STREAM_FEED, (int)convbuf, (int)got);
        space -= (int)got;
    }
}

static void select_track(int index, int autoplay)
{
    if (index < 0 || index >= track_count) return;

    _syscall0(SYS_AUDIO_STREAM_STOP);
    playing = 0;
    paused = 0;
    close_wav();
    selected = index;
    current = index;
    play_base_ms = 0;
    pause_ms = 0;
    status[0] = '\0';

    if (load_wav(tracks[index].path) < 0) {
        strcpy(status, "Unsupported or unreadable WAV.");
        current = -1;
        return;
    }
    if (autoplay)
        audio_start_at(0);
    else
        lseek(wav_fd, (int)wav_data_off, SEEK_SET);
}

static void seek_to_ms(uint32_t ms)
{
    if (!wav_ok) return;
    if (ms > wav_duration_ms) ms = wav_duration_ms;
    uint32_t frame = (uint32_t)(((uint64_t)ms * wav_rate) / 1000);
    if (frame >= wav_total_frames) frame = wav_total_frames > 0 ?
                                        wav_total_frames - 1 : 0;

    if (playing) {
        audio_start_at(frame);
    } else if (paused) {
        pause_ms = ms;
    } else {
        play_base_ms = ms;
        wav_pos = frame;
        wav_eof = 0;
        lseek(wav_fd, (int)(wav_data_off + frame * wav_block), SEEK_SET);
        hist_reset();
    }
}

static void toggle_play(void)
{
    if (!wav_ok) return;

    if (playing) {
        pause_ms = current_time_ms();
        _syscall0(SYS_AUDIO_STREAM_STOP);
        playing = 0;
        paused = 1;
    } else {
        uint32_t ms = paused ? pause_ms : play_base_ms;
        uint32_t frame = (uint32_t)(((uint64_t)ms * wav_rate) / 1000);
        if (frame >= wav_total_frames) frame = 0;
        audio_start_at(frame);
    }
}

static void next_track(void)
{
    if (track_count == 0) return;
    int n = (current >= 0 ? current + 1 : 0);
    if (n >= track_count) n = 0;
    select_track(n, 1);
}

static void prev_track(void)
{
    if (track_count == 0) return;
    int n = (current >= 0 ? current - 1 : track_count - 1);
    if (n < 0) n = track_count - 1;
    select_track(n, 1);
}

static int scope_hist_sample(uint32_t idx)
{
    if (hist_total == 0) return 128;
    uint32_t base = hist_total > HIST_SIZE ? hist_total - HIST_SIZE : 0;
    if (idx < base || idx >= hist_total) return 128;
    return hist[idx % HIST_SIZE];
}

static int scope_target(void)
{
    if (!wav_ok) return -1;

    uint64_t frame;
    if (playing && !paused) {
        uint32_t pos = (uint32_t)_syscall0(SYS_AUDIO_STREAM_POS);
        int32_t rel = (int32_t)pos - (int32_t)start_pos_ms;
        if (rel < 0) rel = 0;
        frame = ((uint64_t)(uint32_t)rel * wav_rate) / 1000;
    } else if (paused) {
        if (pause_ms <= play_base_ms)
            frame = 0;
        else
            frame = ((uint64_t)(pause_ms - play_base_ms) * wav_rate) / 1000;
    } else {
        return -1;
    }

    if (hist_total == 0) return -1;
    if (frame >= hist_total) frame = hist_total - 1;
    return (int)frame;
}

static void draw_scope(int win, int x, int y, int w, int h)
{
    int top = y + 20;
    int bottom = y + h - 3;
    int center = (top + bottom) / 2;
    int half = (bottom - top) / 2 - 2;
    if (half < 4) half = 4;

    g_fill(win, x, center, w, 1, C_EDGE);
    g_fill(win, x + w / 4, top, 1, bottom - top, C_PANEL2);
    g_fill(win, x + w / 2, top, 1, bottom - top, C_PANEL2);
    g_fill(win, x + (3 * w) / 4, top, 1, bottom - top, C_PANEL2);
    g_text(win, x + 6, y + 3, "OSCILLOSCOPE", C_FAINT, C_BG);

    int target = scope_target();
    int cols = w / 2;
    if (cols < 1) cols = 1;
    int prev_y = center;

    if (target < 0) {
        g_fill(win, x, center, w, 1, C_GREEN);
        return;
    }

    int start = target - SCOPE_SAMPLES + 1;
    uint32_t base = hist_total > HIST_SIZE ? hist_total - HIST_SIZE : 0;
    if (start < (int)base) start = (int)base;

    int search_end = start + SCOPE_SAMPLES / 2;
    for (int i = start; i < search_end && i + 1 < (int)hist_total; i++) {
        int a = scope_hist_sample((uint32_t)i);
        int b = scope_hist_sample((uint32_t)(i + 1));
        if (a < 128 && b >= 128) {
            start = i;
            break;
        }
    }

    for (int c = 0; c < cols; c++) {
        int idx = start + (c * SCOPE_SAMPLES) / cols;
        int sample = scope_hist_sample((uint32_t)idx);
        int yy = center - ((sample - 128) * half) / 128;
        if (yy < top) yy = top;
        if (yy > bottom) yy = bottom;

        int px = x + c * 2;
        if (c == 0) {
            g_fill(win, px, yy, 2, 2, C_GREEN);
        } else {
            int y0 = prev_y < yy ? prev_y : yy;
            int y1 = prev_y < yy ? yy : prev_y;
            g_fill(win, px, y0, 2, y1 - y0 + 1, C_GREEN);
        }
        prev_y = yy;
    }
}

static void draw_button(int win, int x, int y, int w, int h,
                        const char *label, int active)
{
    g_fill(win, x, y, w, h, active ? C_ACCENT : C_PANEL2);
    g_fill(win, x, y, w, 1, active ? C_ACCENT : C_EDGE);
    g_text(win, x + 8, y + (h - 16) / 2, label,
           active ? 0xFF0B0D12u : C_TEXT,
           active ? C_ACCENT : C_PANEL2);
}

static void draw_ui(int win)
{
    char buf[128], t1[16], t2[16];

    g_begin(win);

    g_fill(win, 0, 0, WIN_W, WIN_H, C_BG);
    g_fill(win, 12, 12, 270, WIN_H - 24, C_PANEL);
    g_fill(win, 12, 12, 270, 1, C_EDGE);
    g_text(win, 24, 22, "PLAYLIST", C_ACCENT, C_PANEL);
    sprintf(buf, "%d track%s", track_count, track_count == 1 ? "" : "s");
    g_text(win, 206, 22, buf, C_DIM, C_PANEL);

    int rows_y = 52;
    int row_h = 28;
    int visible = 11;
    if (selected < scroll) scroll = selected;
    if (selected >= scroll + visible) scroll = selected - visible + 1;
    if (scroll < 0) scroll = 0;

    if (track_count == 0) {
        g_text(win, 24, rows_y + 8, "No WAV files found.", C_TEXT, C_PANEL);
        g_text(win, 24, rows_y + 32, "Put .wav files in /MUSIC", C_DIM, C_PANEL);
    } else {
        for (int i = 0; i < visible; i++) {
            int idx = scroll + i;
            if (idx >= track_count) break;
            int y = rows_y + i * row_h;
            int is_sel = (idx == selected);
            int is_cur = (idx == current);
            uint32_t bg = is_sel ? C_SEL : C_PANEL;
            g_fill(win, 18, y, 258, row_h - 2, bg);
            char name[36];
            copy_trunc(name, tracks[idx].name, 30);
            if (is_cur) {
                g_fill(win, 18, y + 6, 3, row_h - 14, C_GREEN);
                g_text(win, 26, y + 5, name,
                       playing && is_cur ? C_GREEN : C_TEXT, bg);
            } else {
                g_text(win, 26, y + 5, name, C_TEXT, bg);
            }
        }
    }

    int px = 294;
    int pw = WIN_W - px - 12;
    g_fill(win, px, 12, pw, WIN_H - 24, C_PANEL);
    g_fill(win, px, 12, pw, 1, C_EDGE);
    g_text(win, px + 12, 22, "NOW PLAYING", C_ACCENT, C_PANEL);

    const char *title = "Nothing selected";
    if (current >= 0 && current < track_count)
        title = tracks[current].name;
    copy_trunc(buf, title, 38);
    g_text(win, px + 12, 44, buf, C_TEXT, C_PANEL);

    const char *state = "Stopped";
    if (playing) state = paused ? "Paused" : "Playing";
    else if (paused) state = "Paused";
    uint32_t state_col = playing && !paused ? C_GREEN : C_DIM;
    g_text(win, px + 12, 66, state, state_col, C_PANEL);

    uint32_t cur_ms = current_time_ms();
    fmt_time(cur_ms, t1);
    fmt_time(wav_ok ? wav_duration_ms : 0, t2);
    sprintf(buf, "%s / %s", t1, t2);
    g_text(win, px + 12, 88, buf, C_DIM, C_PANEL);

    if (status[0])
        g_text(win, px + 12, 88, status, C_RED, C_PANEL);

    int vx = px + 12;
    int vy = 112;
    int vw = pw - 24;
    int vh = 128;
    g_fill(win, vx, vy, vw, vh, C_BG);
    g_fill(win, vx, vy, vw, 1, C_EDGE);
    g_fill(win, vx, vy + vh - 1, vw, 1, C_EDGE);
    draw_scope(win, vx, vy, vw, vh);

    int prog_x = px + 12;
    int prog_y = 260;
    int prog_w = pw - 24;
    g_fill(win, prog_x, prog_y, prog_w, 7, C_PANEL2);
    int fill_w = 0;
    if (wav_ok && wav_duration_ms > 0)
        fill_w = (int)(((uint64_t)cur_ms * (uint32_t)prog_w) /
                       wav_duration_ms);
    if (fill_w < 0) fill_w = 0;
    if (fill_w > prog_w) fill_w = prog_w;
    if (fill_w > 0)
        g_fill(win, prog_x, prog_y, fill_w, 7, C_ACCENT);
    if (fill_w > 4)
        g_fill(win, prog_x + fill_w - 4, prog_y - 3, 8, 13, C_TEXT);

    int by = 282;
    draw_button(win, px + 12, by, 48, 30, "Prev", 0);
    draw_button(win, px + 64, by, 68, 30,
                playing ? "Pause" : "Play", playing);
    draw_button(win, px + 136, by, 48, 30, "Next", 0);
    draw_button(win, px + 188, by, 48, 30, "Stop", 0);

    int vol_y = 330;
    g_text(win, px + 12, vol_y + 3, "Volume", C_DIM, C_PANEL);
    int vs_x = px + 78;
    int vs_w = 180;
    g_fill(win, vs_x, vol_y + 6, vs_w, 7, C_PANEL2);
    int vfill = local_volume * vs_w / 100;
    if (vfill > 0)
        g_fill(win, vs_x, vol_y + 6, vfill, 7, C_ACCENT);
    if (vfill > 4)
        g_fill(win, vs_x + vfill - 4, vol_y + 2, 8, 15, C_TEXT);
    sprintf(buf, "%d%%", local_volume);
    g_text(win, px + 266, vol_y + 2, buf, C_TEXT, C_PANEL);

    g_text(win, px + 12, 354, "Space play/pause   N/P track", C_FAINT, C_PANEL);
    g_text(win, px + 12, 370, "Left/Right seek   Up/Down select", C_FAINT, C_PANEL);

    g_end(win);
    _syscall0(SYS_GUI_WM_PUMP);
}

static int handle_event(int win, int *quit)
{
    int ev[5];
    int r;
    while ((r = _syscall2(SYS_GUI_WIN_EVENT, win, (int)ev)) > 0) {
        if (r == 1 && ev[1]) {
            int key = ev[3];
            int ext = ev[4];
            int scan = ev[2];
            if (key == 0x1B) {
                *quit = 1;
            } else if (key == ' ') {
                toggle_play();
            } else if (key == 'n' || key == 'N') {
                next_track();
            } else if (key == 'p' || key == 'P') {
                prev_track();
            } else if (key == 's' || key == 'S') {
                audio_stop();
            } else if (key == 'k' || (ext && scan == 0x48)) {
                if (selected > 0) selected--;
            } else if (key == 'j' || (ext && scan == 0x50)) {
                if (selected + 1 < track_count) selected++;
            } else if (key == '\n' || key == '\r') {
                if (track_count > 0) select_track(selected, 1);
            } else if (key == 'a' || (ext && scan == 0x4B)) {
                uint32_t t = current_time_ms();
                seek_to_ms(t > 5000 ? t - 5000 : 0);
            } else if (key == 'd' || (ext && scan == 0x4D)) {
                seek_to_ms(current_time_ms() + 5000);
            } else if (key == '-' || key == '_') {
                if (local_volume >= 5) local_volume -= 5;
            } else if (key == '+' || key == '=') {
                if (local_volume <= 95) local_volume += 5;
            }
        } else if (r == 2 && ev[1] == 1 && ev[4] == 1) {
            int mx = ev[2], my = ev[3];

            if (mx >= 18 && mx < 276 && my >= 52 &&
                my < 52 + 11 * 28) {
                int idx = scroll + (my - 52) / 28;
                if (idx >= 0 && idx < track_count) {
                    selected = idx;
                    select_track(idx, 1);
                }
            } else if (mx >= 306 && mx < 616 && my >= 254 &&
                       my < 272) {
                if (wav_ok && wav_duration_ms > 0) {
                    uint32_t ms = (uint32_t)(((uint64_t)(mx - 306) *
                                             wav_duration_ms) / 310);
                    seek_to_ms(ms);
                }
            } else if (my >= 282 && my < 312) {
                if (mx >= 306 && mx < 354) {
                    prev_track();
                } else if (mx >= 358 && mx < 426) {
                    toggle_play();
                } else if (mx >= 430 && mx < 478) {
                    next_track();
                } else if (mx >= 482 && mx < 530) {
                    audio_stop();
                }
            } else if (mx >= 372 && mx < 552 && my >= 326 &&
                       my < 348) {
                int v = (mx - 372) * 100 / 180;
                if (v < 0) v = 0;
                if (v > 100) v = 100;
                local_volume = v;
            }
        }
    }
    return r;
}

int main(void)
{
    scan_tracks();

    int sw = 1024, sh = 768;
    int info[4];
    info[0] = sw; info[1] = sh;
    _syscall1(SYS_GUI_GETINFO, (int)info);
    sw = info[0];
    sh = info[1];

    int win = _syscall5(SYS_GUI_WIN_CREATE, (int)"Music Player",
                        (sw - WIN_W) / 2, (sh - WIN_H) / 2,
                        WIN_W, WIN_H);
    if (win < 0) return 0;

    if (track_count > 0) {
        select_track(0, 1);
    }
    draw_ui(win);

    int quit = 0;
    while (!quit) {
        feed_audio();

        if (playing && !paused && wav_ok && wav_eof &&
            current_time_ms() + 80 >= wav_duration_ms) {
            if (current + 1 < track_count) {
                select_track(current + 1, 1);
            } else {
                audio_stop();
            }
        }

        draw_ui(win);

        int r = handle_event(win, &quit);
        if (r < 0) quit = 1;

        _syscall1(SYS_SLEEP, 40);
    }

    _syscall0(SYS_AUDIO_STREAM_STOP);
    close_wav();
    _syscall1(SYS_GUI_WIN_CLOSE, win);
    return 0;
}
