/* ZurichTube - Ring-3 video player
 *
 * Plays a local ZVID file directly from disk:
 *   /VIDEO.ZVD, /disks/hda/VIDEO.ZVD, or /disks/hdb/VIDEO.ZVD
 * If no local file exists it falls back to the host proxy stream.
 *
 * ZVID format:
 *   36-byte header: "ZVID", version, width, height, fps, audio_rate,
 *                   channels, format, reserved
 *   repeated chunks: u32 type, u32 length, payload
 *     type 1 = video frame (RGB565LE if format=1, BGRA if format=0)
 *     type 2 = u8 mono PCM audio
 *     type 3 = end
 */

#include "../lib/libc/stdio.h"
#include "../lib/libc/stdlib.h"
#include "../lib/libc/string.h"
#include "../lib/libc/unistd.h"
#include "../lib/libc/syscall.h"

#define PROXY_IP     0x0A000202u   /* 10.0.2.2 = QEMU host */
#define PROXY_PORT   8080
#define MAX_W        800
#define MAX_H        600
#define MAX_AUDIO    8192
#define MAX_AUDIO_TRACK (8 * 1024 * 1024)
#define AUDIO_LEAD   (128 * 1024)
#define MAX_VIDEOS   12

#define PLAY_END     0
#define PLAY_EXIT    1
#define PLAY_LIBRARY 2
#define PLAY_NEXT    3
#define PLAY_PREV    4

static int video_multi;

typedef struct __attribute__((packed)) {
    char magic[4];
    unsigned int version;
    unsigned int width;
    unsigned int height;
    unsigned int fps;
    unsigned int audio_rate;
    unsigned int channels;
    unsigned int format;
    unsigned int reserved;
} zvid_header_t;

static unsigned char video_buf[MAX_W * MAX_H * 4];
static unsigned short video16_buf[MAX_W * MAX_H];
static unsigned char audio_buf[MAX_AUDIO];

static int local_source;

static int read_full(int h, void *buf, unsigned int len, int win)
{
    unsigned char *p = (unsigned char *)buf;
    unsigned int off = 0;
    int timeouts = 0;

    if (local_source) {
        while (off < len) {
            int n = read(h, p + off, len - off);
            if (n > 0)
                off += (unsigned int)n;
            else
                break;
        }
        return (int)off;
    }

    while (off < len) {
        int n = _syscall3(SYS_HTTP_STREAM_READ, h, (int)(p + off), len - off);
        if (n > 0) {
            off += (unsigned int)n;
            timeouts = 0;
        } else if (n == 0) {
            return (int)off;
        } else if (n == -2) {
            if (++timeouts > 500) return -1;
            if (win >= 0)
                _syscall0(SYS_GUI_WM_PUMP);
            _syscall1(SYS_SLEEP, 1);
        } else {
            return -1;
        }
    }
    return (int)off;
}

static void audio_begin(unsigned int rate, unsigned char *pre,
                        unsigned int prelen, unsigned char *extra,
                        unsigned int extralen)
{
    _syscall2(SYS_AUDIO_STREAM_START, (int)rate, 0);
    if (prelen)
        _syscall2(SYS_AUDIO_STREAM_FEED, (int)pre, (int)prelen);
    if (extralen)
        _syscall2(SYS_AUDIO_STREAM_FEED, (int)extra, (int)extralen);
    _syscall2(SYS_AUDIO_STREAM_START, (int)rate, 1);
}

static int window_closed(int win)
{
    int ev[5];
    int r;
    while ((r = _syscall2(SYS_GUI_WIN_EVENT, win, (int)ev)) > 0) {
        if (r == 1 && ev[1] && ev[3] == 0x1B)
            return 1;
    }
    return r < 0;
}

static int video_events(int win)
{
    int ev[5];
    int r;
    while ((r = _syscall2(SYS_GUI_WIN_EVENT, win, (int)ev)) > 0) {
        if (r != 1 || !ev[1])
            continue;
        int key = ev[3];
        if (key == 0x1B)
            return video_multi ? PLAY_LIBRARY : PLAY_EXIT;
        if (key == 'l' || key == 'L')
            return video_multi ? PLAY_LIBRARY : 0;
        if (key == 'n' || key == 'N')
            return video_multi ? PLAY_NEXT : 0;
        if (key == 'p' || key == 'P')
            return video_multi ? PLAY_PREV : 0;
    }
    return r < 0 ? PLAY_EXIT : 0;
}

static void show_error(const char *msg)
{
    int win = _syscall5(SYS_GUI_WIN_CREATE, (int)"ZurichTube",
                        260, 240, 520, 150);
    if (win < 0) return;

    _syscall1(SYS_GUI_WIN_BEGIN, win);
    _syscall5(SYS_GUI_WIN_FILL, win, 0, (520 & 0xFFFF) | (150 << 16),
              0xFF14161E, 0);
    _syscall5(SYS_GUI_WIN_TEXT, win, (14 & 0xFFFF) | (16 << 16),
              (int)"ZurichTube", 0xFF71B5EB, 0xFF14161E);
    _syscall5(SYS_GUI_WIN_TEXT, win, (14 & 0xFFFF) | (48 << 16),
              (int)msg, 0xFFD6D9E0, 0xFF14161E);
    _syscall5(SYS_GUI_WIN_TEXT, win, (14 & 0xFFFF) | (76 << 16),
              (int)"Put a video on the video disk, or start the host proxy.",
              0xFF90949B, 0xFF14161E);
    _syscall5(SYS_GUI_WIN_TEXT, win, (14 & 0xFFFF) | (104 << 16),
              (int)"Esc closes this window.", 0xFF90949B, 0xFF14161E);
    _syscall1(SYS_GUI_WIN_END, win);
    _syscall0(SYS_GUI_WM_PUMP);

    for (;;) {
        if (window_closed(win)) break;
        _syscall0(SYS_GUI_WM_PUMP);
        _syscall1(SYS_SLEEP, 20);
    }
    _syscall1(SYS_GUI_WIN_CLOSE, win);
}

static char video_paths[MAX_VIDEOS][96];
static char video_names[MAX_VIDEOS][16];
static int video_count;

static int zvd_name(const char *name)
{
    int n = 0;
    while (name[n]) n++;
    if (n < 4 || name[n - 4] != '.') return 0;
    char a = name[n - 3] | 0x20;
    char b = name[n - 2] | 0x20;
    char c = name[n - 1] | 0x20;
    return a == 'z' && b == 'v' && c == 'd';
}

static void video_add(const char *dir, const char *name)
{
    if (video_count >= MAX_VIDEOS || !zvd_name(name)) return;

    char path[96];
    int n = 0;
    while (dir[n] && n < 80) { path[n] = dir[n]; n++; }
    if (n > 0 && path[n - 1] != '/' && n < 90) path[n++] = '/';
    int j = 0;
    while (name[j] && n < 95) path[n++] = name[j++];
    path[n] = '\0';

    for (int i = 0; i < video_count; i++)
        if (strcmp(video_paths[i], path) == 0) return;

    for (int i = 0; i <= n && i < 96; i++)
        video_paths[video_count][i] = path[i];
    int k = 0;
    while (name[k] && k < 15) { video_names[video_count][k] = name[k]; k++; }
    video_names[video_count][k] = '\0';
    video_count++;
}

static void scan_videos(void)
{
    static unsigned char dbuf[4096];
    const char *dirs[] = { "/disks/hdb", "/disks/hda", "/media", "/" };

    video_count = 0;
    for (int d = 0; d < 4; d++) {
        int bytes = getdents(dirs[d], dbuf, sizeof(dbuf));
        if (bytes <= 0) continue;
        int pos = 0;
        while (pos < bytes) {
            unsigned short reclen = *(unsigned short *)(dbuf + pos + 4);
            unsigned char type = dbuf[pos + 6];
            const char *name = (const char *)(dbuf + pos + 7);
            if (reclen == 0) break;
            if (type != 4) video_add(dirs[d], name);
            pos += reclen;
        }
    }
}

static void library_draw(int win, int sel, int w, int h)
{
    _syscall1(SYS_GUI_WIN_BEGIN, win);
    _syscall5(SYS_GUI_WIN_FILL, win, 0, (w & 0xFFFF) | (h << 16),
              0xFF14161E, 0);
    _syscall5(SYS_GUI_WIN_TEXT, win, 20 | (16 << 16),
              (int)"ZurichTube Library", 0xFF71B5EB, 0xFF14161E);
    _syscall5(SYS_GUI_WIN_TEXT, win, 20 | (38 << 16),
              (int)"Select a video", 0xFF90949B, 0xFF14161E);

    for (int i = 0; i < video_count; i++) {
        int ry = 62 + i * 32;
        uint32_t bg = (i == sel) ? 0xFF243047 : 0xFF1B1F2A;
        uint32_t fg = (i == sel) ? 0xFFFFFFFF : 0xFFD6D9E0;
        _syscall5(SYS_GUI_WIN_FILL, win, 12 | (ry << 16),
                  ((w - 24) & 0xFFFF) | (28 << 16), bg, 0);
        _syscall5(SYS_GUI_WIN_TEXT, win, 24 | ((ry + 8) << 16),
                  (int)video_names[i], fg, bg);
    }

    _syscall5(SYS_GUI_WIN_TEXT, win,
              20 | ((62 + video_count * 32 + 8) << 16),
              (int)"Esc exits. N/P skip while playing.", 0xFF90949B, 0xFF14161E);
    _syscall1(SYS_GUI_WIN_END, win);
    _syscall0(SYS_GUI_WM_PUMP);
}

static int show_library(int start_sel)
{
    int w = 560;
    int h = 62 + video_count * 32 + 30;
    int info[4] = { 1024, 768, 0, 0 };
    _syscall1(SYS_GUI_GETINFO, (int)info);

    int x = (info[0] - w) / 2;
    int y = (info[1] - h) / 2;
    if (y < 30) y = 30;

    int win = _syscall5(SYS_GUI_WIN_CREATE, (int)"ZurichTube Library",
                        x, y, w, h);
    if (win < 0) return -1;

    int sel = start_sel;
    if (sel < 0 || sel >= video_count) sel = 0;
    library_draw(win, sel, w, h);

    for (;;) {
        int ev[5];
        int r;
        int changed = 0;

        while ((r = _syscall2(SYS_GUI_WIN_EVENT, win, (int)ev)) > 0) {
            if (r == 1 && ev[1]) {
                int key = ev[3];
                if (key == 0x1B) {
                    _syscall1(SYS_GUI_WIN_CLOSE, win);
                    return -1;
                }
                if (key == 'k' || (ev[4] && ev[2] == 0x48)) {
                    sel--;
                    changed = 1;
                } else if (key == 'j' || (ev[4] && ev[2] == 0x50)) {
                    sel++;
                    changed = 1;
                } else if (key == '\n' || key == '\r') {
                    _syscall1(SYS_GUI_WIN_CLOSE, win);
                    return sel;
                }
                if (sel < 0) sel = video_count - 1;
                if (sel >= video_count) sel = 0;
            } else if (r == 2 && ev[1] == 1 && ev[4] == 1) {
                int mx = ev[2], my = ev[3];
                int row = (my - 62) / 32;
                if (mx >= 12 && mx < w - 12 && my >= 62 &&
                    row >= 0 && row < video_count) {
                    _syscall1(SYS_GUI_WIN_CLOSE, win);
                    return row;
                }
            }
        }
        if (r < 0) return -1;
        if (changed) library_draw(win, sel, w, h);
        _syscall0(SYS_GUI_WM_PUMP);
        _syscall1(SYS_SLEEP, 20);
    }
}

static int play_source(const char *path)
{
    local_source = 0;
    int h = -1;

    if (path) {
        local_source = 1;
        h = open(path, 0);
    } else {
        for (int attempt = 0; attempt < 3 && h < 0; attempt++) {
            h = _syscall3(SYS_HTTP_STREAM_OPEN, (int)PROXY_IP, PROXY_PORT,
                          (int)"/stream");
            if (h < 0)
                _syscall1(SYS_SLEEP, 300);
        }
    }
    if (h < 0) {
        show_error("No local video and the proxy is not running.");
        return video_multi ? PLAY_LIBRARY : PLAY_EXIT;
    }

    zvid_header_t hdr;
    if (read_full(h, &hdr, sizeof(hdr), -1) != (int)sizeof(hdr) ||
        hdr.magic[0] != 'Z' || hdr.magic[1] != 'V' ||
        hdr.magic[2] != 'I' || hdr.magic[3] != 'D') {
        if (local_source) close(h);
        else _syscall1(SYS_HTTP_STREAM_CLOSE, h);
        show_error("Bad ZVID video header.");
        return video_multi ? PLAY_LIBRARY : PLAY_EXIT;
    }

    unsigned int w = hdr.width;
    unsigned int hgt = hdr.height;
    unsigned int fps = hdr.fps;
    unsigned int rate = hdr.audio_rate;
    unsigned int format = hdr.format;

    if (format > 1) format = 0;

    if (w < 32 || hgt < 32 || w > MAX_W || hgt > MAX_H ||
        w * hgt * 4 > sizeof(video_buf) ||
        (format == 1 && w * hgt * 2 > sizeof(video16_buf))) {
        if (local_source) close(h);
        else _syscall1(SYS_HTTP_STREAM_CLOSE, h);
        show_error("Video dimensions are too large.");
        return video_multi ? PLAY_LIBRARY : PLAY_EXIT;
    }
    if (fps < 1 || fps > 60) fps = 10;

    unsigned int frame_bytes = w * hgt * (format == 1 ? 2 : 4);

    int fbinfo[4];
    fbinfo[0] = 1024; fbinfo[1] = 768;
    _syscall1(SYS_GUI_GETINFO, (int)fbinfo);

    const char *win_title = local_source ? "ZurichTube - Local" : "ZurichTube";
    int win = _syscall5(SYS_GUI_WIN_CREATE, (int)win_title,
                        (fbinfo[0] - (int)w) / 2,
                        (fbinfo[1] - (int)hgt) / 2,
                        (int)w, (int)hgt);
    if (win < 0) {
        if (local_source) close(h);
        else _syscall1(SYS_HTTP_STREAM_CLOSE, h);
        show_error("Could not create video window.");
        return video_multi ? PLAY_LIBRARY : PLAY_EXIT;
    }

    _syscall1(SYS_GUI_WIN_BEGIN, win);
    _syscall5(SYS_GUI_WIN_FILL, win, 0, ((int)w & 0xFFFF) | ((int)hgt << 16),
              0xFF101218, 0);
    _syscall5(SYS_GUI_WIN_TEXT, win,
              (((int)w / 2 - 40) & 0xFFFF) | (((int)hgt / 2) << 16),
              (int)"Buffering...", 0xFFD6D9E0, 0xFF101218);
    _syscall1(SYS_GUI_WIN_END, win);
    _syscall0(SYS_GUI_WM_PUMP);

    int audio_started = 0;
    int frames_shown = 0;
    static unsigned char audio_prebuf[16384];
    unsigned int audio_prelen = 0;
    unsigned int audio_len = 0, audio_fed = 0;
    unsigned char *audio_track = NULL;
    int audio_pending = 0;
    int have_pending = 0;
    unsigned int pending_type = 0, pending_len = 0;
    unsigned int frame_ms = 1000 / fps;
    unsigned int frame_no = 0;
    unsigned int av_base = 0;
    unsigned int audio_start_ms = 0;
    unsigned int audio_base_frame = 0;
    int clock_started = 0;
    int audio_clock = 0;

    unsigned int first_chunk[2];
    if (read_full(h, first_chunk, sizeof(first_chunk), win) ==
        (int)sizeof(first_chunk)) {
        if (first_chunk[0] == 2 && first_chunk[1] > MAX_AUDIO) {
            audio_len = first_chunk[1];
            if (audio_len > MAX_AUDIO_TRACK) {
                if (local_source) close(h);
                else _syscall1(SYS_HTTP_STREAM_CLOSE, h);
                _syscall1(SYS_GUI_WIN_CLOSE, win);
                show_error("Audio track is too large for this player.");
                return video_multi ? PLAY_LIBRARY : PLAY_EXIT;
            }
            audio_track = (unsigned char *)malloc(audio_len);
            if (!audio_track) {
                if (local_source) close(h);
                else _syscall1(SYS_HTTP_STREAM_CLOSE, h);
                _syscall1(SYS_GUI_WIN_CLOSE, win);
                show_error("Not enough memory for the audio track.");
                return video_multi ? PLAY_LIBRARY : PLAY_EXIT;
            }
            unsigned int off = 0;
            while (off < audio_len) {
                unsigned int n = audio_len - off;
                if (n > 262144) n = 262144;
                if (read_full(h, audio_track + off, n, win) != (int)n) {
                    if (local_source) close(h);
                    else _syscall1(SYS_HTTP_STREAM_CLOSE, h);
                    free(audio_track);
                    _syscall1(SYS_GUI_WIN_CLOSE, win);
                    show_error("Truncated audio track.");
                    return video_multi ? PLAY_LIBRARY : PLAY_EXIT;
                }
                off += n;
                _syscall0(SYS_GUI_WM_PUMP);
            }
            audio_pending = 1;
        } else {
            have_pending = 1;
            pending_type = first_chunk[0];
            pending_len = first_chunk[1];
        }
    }

    int result = PLAY_END;

    for (;;) {
        if (audio_len && audio_started) {
            int space = _syscall0(SYS_AUDIO_STREAM_FREE);
            while (space > 0 && audio_fed < audio_len) {
                unsigned int n = audio_len - audio_fed;
                if (n > 32768) n = 32768;
                if ((int)n > space) n = (unsigned int)space;
                _syscall2(SYS_AUDIO_STREAM_FEED,
                          (int)(audio_track + audio_fed), (int)n);
                audio_fed += n;
                space -= (int)n;
            }
        }

        unsigned int type, len;
        if (have_pending) {
            type = pending_type;
            len = pending_len;
            have_pending = 0;
        } else {
            unsigned int chunk[2];
            if (read_full(h, chunk, sizeof(chunk), win) != (int)sizeof(chunk))
                break;
            type = chunk[0];
            len = chunk[1];
        }

        if (type == 1) {
            if (len != frame_bytes) {
                unsigned int left = len;
                while (left > 0) {
                    unsigned int n = left > MAX_AUDIO ? MAX_AUDIO : left;
                    if (read_full(h, audio_buf, n, win) != (int)n) break;
                    left -= n;
                }
            } else {
                int got;
                if (format == 1)
                    got = read_full(h, video16_buf, len, win);
                else
                    got = read_full(h, video_buf, len, win);
                if (got != (int)len)
                    break;

                unsigned int now = (unsigned int)_syscall0(SYS_GET_TICKS);

                if (!clock_started) {
                    if (format == 1) {
                        unsigned short *src = video16_buf;
                        unsigned int *dst = (unsigned int *)video_buf;
                        unsigned int pixels = w * hgt;
                        for (unsigned int i = 0; i < pixels; i++) {
                            unsigned int c = src[i];
                            unsigned int r = (c >> 11) & 0x1F;
                            unsigned int g = (c >> 5) & 0x3F;
                            unsigned int b = c & 0x1F;
                            r = (r << 3) | (r >> 2);
                            g = (g << 2) | (g >> 4);
                            b = (b << 3) | (b >> 2);
                            dst[i] = 0xFF000000 |
                                     (r << 16) | (g << 8) | b;
                        }
                    }
                    if (_syscall5(SYS_GUI_WIN_BLIT, win, (int)video_buf,
                                  (int)w, (int)hgt, 0) < 0)
                        break;
                    frames_shown++;
                    if (audio_pending) {
                        unsigned int prefill = audio_len < AUDIO_LEAD ?
                                               audio_len : AUDIO_LEAD;
                        audio_begin(rate, audio_track, prefill, 0, 0);
                        audio_fed = prefill;
                        audio_started = 1;
                        audio_pending = 0;
                    }
                    if (audio_started) {
                        audio_start_ms = (unsigned int)
                                         _syscall0(SYS_AUDIO_STREAM_POS);
                        audio_base_frame = 0;
                        audio_clock = 1;
                    } else {
                        av_base = (unsigned int)
                                  _syscall0(SYS_GET_TICKS);
                    }
                    clock_started = 1;
                    frame_no = 1;
                    continue;
                }

                int drop = 0;
                if (audio_clock) {
                    unsigned int apos = (unsigned int)
                                        _syscall0(SYS_AUDIO_STREAM_POS);
                    int rel = (int)apos - (int)audio_start_ms;
                    int due = (int)(frame_no - audio_base_frame) *
                              (int)frame_ms;

                    if (rel > due + (int)frame_ms) {
                        drop = 1;
                    } else {
                        int waits = 0;
                        while (rel + 10 < due && waits < 500) {
                            _syscall1(SYS_SLEEP, 10);
                            apos = (unsigned int)
                                   _syscall0(SYS_AUDIO_STREAM_POS);
                            rel = (int)apos - (int)audio_start_ms;
                            waits++;
                        }
                    }
                } else {
                    unsigned int due = av_base + frame_no * frame_ms;
                    if ((int)(now - due) > (int)frame_ms) {
                        drop = 1;
                    } else if ((int)(due - now) > 0) {
                        _syscall1(SYS_SLEEP, (int)(due - now));
                    }
                }

                if (drop) {
                    frame_no++;
                    continue;
                }

                if (format == 1) {
                    unsigned short *src = video16_buf;
                    unsigned int *dst = (unsigned int *)video_buf;
                    unsigned int pixels = w * hgt;
                    for (unsigned int i = 0; i < pixels; i++) {
                        unsigned int c = src[i];
                        unsigned int r = (c >> 11) & 0x1F;
                        unsigned int g = (c >> 5) & 0x3F;
                        unsigned int b = c & 0x1F;
                        r = (r << 3) | (r >> 2);
                        g = (g << 2) | (g >> 4);
                        b = (b << 3) | (b >> 2);
                        dst[i] = 0xFF000000 |
                                 (r << 16) | (g << 8) | b;
                    }
                }
                if (_syscall5(SYS_GUI_WIN_BLIT, win, (int)video_buf,
                              (int)w, (int)hgt, 0) < 0)
                    break;
                frames_shown++;
                frame_no++;
            }

        } else if (type == 2) {
            unsigned int left = len;
            while (left > 0) {
                unsigned int n = left > MAX_AUDIO ? MAX_AUDIO : left;
                if (read_full(h, audio_buf, n, win) != (int)n)
                    goto done;

                if (!audio_started) {
                    if (audio_prelen + n <= sizeof(audio_prebuf)) {
                        memcpy(audio_prebuf + audio_prelen, audio_buf, n);
                        audio_prelen += n;
                        if (audio_prelen >= sizeof(audio_prebuf)) {
                            audio_begin(rate, audio_prebuf, audio_prelen, 0, 0);
                            audio_prelen = 0;
                            audio_started = 1;
                            if (clock_started) {
                                audio_start_ms = (unsigned int)
                                                 _syscall0(SYS_AUDIO_STREAM_POS);
                                audio_base_frame = frame_no ? frame_no - 1 : 0;
                                audio_clock = 1;
                            }
                        }
                    } else {
                        audio_begin(rate, audio_prebuf, audio_prelen,
                                    audio_buf, n);
                        audio_prelen = 0;
                        audio_started = 1;
                        if (clock_started) {
                            audio_start_ms = (unsigned int)
                                             _syscall0(SYS_AUDIO_STREAM_POS);
                            audio_base_frame = frame_no ? frame_no - 1 : 0;
                            audio_clock = 1;
                        }
                    }
                } else {
                    _syscall2(SYS_AUDIO_STREAM_FEED, (int)audio_buf, (int)n);
                }
                left -= n;
            }
        } else if (type == 3) {
            break;
        } else {
            break;
        }

        int cmd = video_events(win);
        if (cmd) {
            result = cmd;
            break;
        }
        _syscall0(SYS_GUI_WM_PUMP);
    }

done:
    if (!audio_started && audio_prelen) {
        audio_begin(rate, audio_prebuf, audio_prelen, 0, 0);
        audio_started = 1;
    }
    _syscall0(SYS_AUDIO_STREAM_STOP);
    if (local_source) close(h);
    else _syscall1(SYS_HTTP_STREAM_CLOSE, h);
    _syscall1(SYS_GUI_WIN_CLOSE, win);
    if (audio_track)
        free(audio_track);

    if (frames_shown == 0) {
        show_error("No video frames could be decoded from this file.");
        return video_multi ? PLAY_LIBRARY : PLAY_EXIT;
    }
    return result;
}

int main(void)
{
    scan_videos();

    if (video_count == 0) {
        video_multi = 0;
        return play_source(NULL) == PLAY_EXIT ? 0 : 0;
    }

    if (video_count == 1) {
        video_multi = 0;
        play_source(video_paths[0]);
        return 0;
    }

    video_multi = 1;
    int cur = 0;
    for (;;) {
        int sel = show_library(cur);
        if (sel < 0)
            return 0;

        int r = play_source(video_paths[sel]);
        if (r == PLAY_EXIT)
            return 0;
        if (r == PLAY_NEXT) {
            cur = (sel + 1) % video_count;
            continue;
        }
        if (r == PLAY_PREV) {
            cur = (sel + video_count - 1) % video_count;
            continue;
        }
        cur = sel;
    }
}
