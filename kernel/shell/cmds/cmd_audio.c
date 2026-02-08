/* Audio Shell Commands
 * wavplay - Play WAV files from the filesystem
 */

#include <shell/builtins.h>
#include <drivers/wav.h>
#include <drivers/vga.h>
#include <drivers/serial.h>
#include <fs/vfs.h>
#include <mm/heap.h>
#include <string.h>


#define WAV_HEADER_BUF 512

static void build_path(char *out, const char *prefix, const char *name)
{
    int len = 0;
    while (prefix[len]) {
        out[len] = prefix[len];
        len++;
    }
    int i = 0;
    while (name[i] && len < 255) {
        out[len++] = name[i++];
    }
    out[len] = '\0';
}

static void print_time(uint32_t seconds)
{
    uint32_t min = seconds / 60;
    uint32_t sec = seconds % 60;
    vga_put_dec(min);
    vga_puts(":");
    if (sec < 10) vga_puts("0");
    vga_put_dec(sec);
}

void cmd_wavplay(int argc, char **argv)
{
    if (argc < 2) {
        vga_puts("Usage: wavplay <file.wav>\n");
        vga_puts("  Plays a WAV file through Sound Blaster 16.\n");
        vga_puts("  Files are searched in /music/, /disks/hda/MUSIC/, then direct path.\n");
        vga_puts("  Supported: PCM WAV, 8/16-bit, mono/stereo, any size\n");
        vga_puts("\n");
        vga_puts("  Controls:\n");
        vga_puts("    Ctrl+C  - Stop playback\n");
        vga_puts("    Ctrl+P  - Pause/Resume\n");
        return;
    }

    const char *filename = argv[1];
    vfs_node_t *node = NULL;
    char music_path[256];

    
    if (filename[0] != '/') {
        build_path(music_path, "/music/", filename);
        node = vfs_lookup(music_path);
    }

    
    if (!node) {
        node = vfs_lookup(filename);
    }

    
    if (!node && filename[0] != '/') {
        build_path(music_path, "/disks/hda/MUSIC/", filename);
        node = vfs_lookup(music_path);
    }

    
    if (!node && filename[0] != '/') {
        char upper[64];
        int i;
        for (i = 0; filename[i] && i < 63; i++) {
            upper[i] = (filename[i] >= 'a' && filename[i] <= 'z')
                        ? filename[i] - 32 : filename[i];
        }
        upper[i] = '\0';
        build_path(music_path, "/disks/hda/MUSIC/", upper);
        node = vfs_lookup(music_path);
    }

    if (!node) {
        vga_puts("wavplay: file not found: ");
        vga_puts(filename);
        vga_puts("\n");
        vga_puts("  Searched: /music/, /disks/hda/MUSIC/, and direct path\n");
        return;
    }

    if (vfs_is_directory(node)) {
        vga_puts("wavplay: is a directory: ");
        vga_puts(filename);
        vga_puts("\n");
        return;
    }

    uint32_t file_size = node->length;
    if (file_size == 0) {
        vga_puts("wavplay: file is empty\n");
        return;
    }

    
    uint8_t header_buf[WAV_HEADER_BUF];
    uint32_t header_read = (file_size < WAV_HEADER_BUF) ? file_size : WAV_HEADER_BUF;

    int bytes_read = vfs_read(node, 0, header_read, header_buf);
    if (bytes_read <= 0) {
        vga_puts("wavplay: read error\n");
        return;
    }

    
    wav_info_t info;
    if (wav_parse_header(header_buf, (uint32_t)bytes_read, &info) != 0) {
        vga_puts("wavplay: invalid WAV file\n");
        return;
    }

    
    if (info.data_offset + info.data_size > file_size) {
        info.data_size = file_size - info.data_offset;
    }

    
    uint32_t duration_secs = 0;
    if (info.sample_rate > 0) {
        uint32_t bps = (info.bits_per_sample / 8) * info.num_channels;
        if (bps > 0) {
            uint32_t total_samples = info.data_size / bps;
            duration_secs = total_samples / info.sample_rate;
        }
    }

    
    vga_puts("\n");
    vga_puts("  Now Playing: ");
    vga_puts(filename);
    vga_puts("\n");
    vga_puts("  Format:   ");
    vga_put_dec(info.sample_rate);
    vga_puts(" Hz, ");
    vga_put_dec(info.bits_per_sample);
    vga_puts("-bit, ");
    if (info.num_channels == 1) {
        vga_puts("mono");
    } else {
        vga_puts("stereo");
    }
    vga_puts("\n");
    vga_puts("  Duration: ");
    print_time(duration_secs);
    vga_puts("  (");
    vga_put_dec(file_size / 1024);
    vga_puts(" KB)\n");
    vga_puts("  Controls: Ctrl+C = Stop, Ctrl+P = Pause/Resume\n");
    vga_puts("\n");

    
    wav_play_streaming(node, &info);
}
