/* WAV File Player
 * Parses RIFF/WAV headers and plays PCM audio through PC speaker using PWM.
 * Supports 8-bit and 16-bit mono/stereo PCM at any sample rate.
 * Stereo is mixed down to mono. 16-bit is converted to 8-bit for PWM output.
 */

#include <drivers/wav.h>
#include <drivers/sb16.h>
#include <drivers/speaker.h>
#include <drivers/pit.h>
#include <drivers/serial.h>
#include <drivers/keyboard.h>
#include <kernel/kernel.h>
#include <fs/vfs.h>
#include <mm/heap.h>
#include <string.h>

#define PIT_BASE_FREQ   1193182
#define PIT_CHANNEL2    0x42
#define PIT_COMMAND     0x43
#define SPEAKER_PORT    0x61

static volatile int playing = 0;
static volatile int paused = 0;
static volatile uint32_t progress_bytes = 0;
static volatile uint32_t total_bytes = 0;

void (*wav_gui_pump_fn)(void) = NULL;

void wav_set_gui_pump(void (*fn)(void))
{
    wav_gui_pump_fn = fn;
}

static void sb16_dsp_write(uint8_t value)
{
    for (int i = 0; i < 1000; i++) {
        if (!(inb(SB16_WRITE_STATUS) & 0x80)) {
            outb(SB16_WRITE, value);
            return;
        }
        inb(0x80);
    }
}

static keyboard_callback_t saved_kb_callback = NULL;

static void audio_kb_handler(char c)
{
    if (c == 3) {  
        playing = 0;
        paused = 0;
    } else if (c == 16) { 
        if (paused) {
            paused = 0;
            if (sb16_is_present()) {
                sb16_dsp_write(DSP_CMD_RESUME_8);
            }
        } else {
            paused = 1;
            if (sb16_is_present()) {
                sb16_dsp_write(DSP_CMD_STOP_8);
            }
        }
    }
}

int wav_parse_header(const uint8_t *data, uint32_t size, wav_info_t *info)
{
    if (!data || !info || size < sizeof(wav_riff_header_t)) {
        return -1;
    }

    memset(info, 0, sizeof(wav_info_t));

    const wav_riff_header_t *riff = (const wav_riff_header_t *)data;
    if (memcmp(riff->riff_id, "RIFF", 4) != 0) {
        serial_puts("[WAV] Not a RIFF file\n");
        return -1;
    }
    if (memcmp(riff->wave_id, "WAVE", 4) != 0) {
        serial_puts("[WAV] Not a WAVE file\n");
        return -1;
    }

    uint32_t offset = sizeof(wav_riff_header_t);
    int found_fmt = 0, found_data = 0;

    while (offset + 8 <= size) {
        const char *chunk_id = (const char *)(data + offset);
        uint32_t chunk_size = *(const uint32_t *)(data + offset + 4);

        if (memcmp(chunk_id, "fmt ", 4) == 0) {
            if (offset + 8 + chunk_size > size) return -1;
            const wav_fmt_chunk_t *fmt = (const wav_fmt_chunk_t *)(data + offset);
            info->audio_format = fmt->audio_format;
            info->num_channels = fmt->num_channels;
            info->sample_rate = fmt->sample_rate;
            info->bits_per_sample = fmt->bits_per_sample;
            found_fmt = 1;

            if (info->audio_format != 1) {
                serial_puts("[WAV] Only PCM format supported\n");
                return -1;
            }
        } else if (memcmp(chunk_id, "data", 4) == 0) {
            info->data_offset = offset + 8;
            info->data_size = chunk_size;
            found_data = 1;
        }

        offset += 8 + chunk_size;
        if (chunk_size & 1) offset++;  

        if (found_fmt && found_data) break;
    }

    if (!found_fmt || !found_data) {
        serial_puts("[WAV] Missing fmt or data chunk\n");
        return -1;
    }

    return 0;
}

static inline uint8_t get_sample_u8(const uint8_t *data, uint32_t sample_idx,
                                     uint16_t channels, uint16_t bits)
{
    if (bits == 8) {
        if (channels == 1) {
            return data[sample_idx];
        } else {
            uint32_t off = sample_idx * channels;
            uint16_t mix = 0;
            for (int c = 0; c < channels; c++) {
                mix += data[off + c];
            }
            return (uint8_t)(mix / channels);
        }
    } else if (bits == 16) {
        uint32_t byte_off = sample_idx * channels * 2;
        if (channels == 1) {
            int16_t s = *(const int16_t *)(data + byte_off);
            return (uint8_t)((s + 32768) >> 8);
        } else {
            int32_t mix = 0;
            for (int c = 0; c < channels; c++) {
                int16_t s = *(const int16_t *)(data + byte_off + c * 2);
                mix += s;
            }
            mix /= channels;
            return (uint8_t)((mix + 32768) >> 8);
        }
    }
    return 128;  
}

static void delay_us_busy(uint32_t us)
{
    for (uint32_t i = 0; i < us; i++) {
        inb(0x80);
    }
}

/*
 * PC speaker PCM playback using PIT channel 2 mode 3 (square wave).
 *
 * Based on reading QEMU's hw/audio/pcspk.c source code:
 *   - ONLY mode 3 produces audio output
 *   - Both port 0x61 bits must stay set (toggling gate restarts stream)
 *   - PIT initial_count controls the square wave frequency
 *   - Counts below ~36 are silenced (PCSPK_MIN_COUNT)
 *   - QEMU samples the PIT output at its internal sample rate
 *
 * The PC speaker can only produce square waves. To play PCM audio,
 * we map each 8-bit sample directly to a PIT divisor. The sample
 * value (0-255) maps linearly to a divisor range. QEMU's audio
 * backend captures the resulting frequency changes and outputs them.
 *
 * This is essentially FM synthesis where the PCM waveform modulates
 * the carrier frequency. The result is lo-fi but recognizable.
 *
 * Divisor mapping:
 *   sample 0   -> divisor 256 (lowest freq, ~4.6 kHz)
 *   sample 128 -> divisor 128 (mid freq, ~9.3 kHz)
 *   sample 255 -> divisor 37  (highest freq, ~32 kHz)
 *
 * The speaker stays ON the entire time - never toggle gate.
 */

static inline void spk_on(void)
{
    outb(SPEAKER_PORT, inb(SPEAKER_PORT) | 0x03);
}

static inline void spk_off(void)
{
    outb(SPEAKER_PORT, inb(SPEAKER_PORT) & 0xFC);
}

static inline void pit2_reload(uint16_t count)
{
    outb(PIT_CHANNEL2, (uint8_t)(count & 0xFF));
    outb(PIT_CHANNEL2, (uint8_t)(count >> 8));
}

/* Map 8-bit unsigned sample to PIT divisor.
 *
 * We want the frequency modulation to produce frequencies in the
 * audible speech range. The PIT base frequency is 1193182 Hz.
 *
 * Divisor 298  -> ~4000 Hz (high)
 * Divisor 1193 -> ~1000 Hz (center)  
 * Divisor 5966 -> ~200 Hz  (low)
 *
 * Sample 255 -> lowest divisor (highest freq)
 * Sample 128 -> center divisor
 * Sample 0   -> highest divisor (lowest freq)
 */
static inline uint16_t sample_to_pit(uint8_t sample)
{
    uint32_t divisor = 5966 - (uint32_t)sample * 5668 / 255;
    return (uint16_t)divisor;
}

static void play_chunk(const uint8_t *data, uint32_t num_samples,
                        uint16_t channels, uint16_t bits,
                        uint32_t delay_us)
{
    uint16_t prev = 0;

    for (uint32_t i = 0; i < num_samples && playing; i++) {
        uint8_t sample = get_sample_u8(data, i, channels, bits);
        uint16_t divisor = sample_to_pit(sample);

        if (divisor != prev) {
            pit2_reload(divisor);
            prev = divisor;
        }

        delay_us_busy(delay_us);
    }
}

void wav_play_pcm(const uint8_t *data, const wav_info_t *info)
{
    if (!data || !info || info->data_size == 0) return;

    uint32_t sample_rate = info->sample_rate;
    uint16_t channels = info->num_channels;
    uint16_t bits = info->bits_per_sample;
    uint32_t bytes_per_sample = (bits / 8) * channels;
    uint32_t total_samples = info->data_size / bytes_per_sample;

    if (total_samples == 0) return;

    serial_printf("[WAV] Playing: %d Hz, %d-bit, %d ch, %d samples\n",
                  sample_rate, bits, channels, total_samples);

    uint32_t sample_delay_us = 1000000 / sample_rate;

    outb(PIT_COMMAND, 0xB6);
    pit2_reload(128);
    spk_on();

    playing = 1;
    play_chunk(data, total_samples, channels, bits, sample_delay_us);

    spk_off();
    playing = 0;
    serial_puts("[WAV] Playback complete\n");
}

static struct vfs_node *stream_node = NULL;
static uint32_t stream_offset = 0;
static uint32_t stream_remaining = 0;
static uint32_t stream_bps = 0;
static uint16_t stream_channels = 0;
static uint16_t stream_bits = 0;
static int stream_convert = 0;
static uint8_t *stream_tmp = NULL;

/* Called from GUI main loop to feed PCM data into the ring buffer.
 * Reads one chunk per call to avoid blocking the GUI. */
void wav_tick(void)
{
    if (!playing && !stream_remaining) return;
    if (!stream_node || stream_remaining == 0) {
        if (stream_remaining == 0 && sb16_is_present()) {
            extern void sb16_ring_mark_done(void);
            sb16_ring_mark_done();
            extern int sb16_playback_finished(void);
            if (sb16_playback_finished()) {
                playing = 0;
                if (saved_kb_callback) {
                    keyboard_set_callback(saved_kb_callback);
                    saved_kb_callback = NULL;
                }
                if (stream_tmp) { kfree(stream_tmp); stream_tmp = NULL; }
                stream_node = NULL;
            }
        }
        return;
    }

    extern uint32_t sb16_ring_write(const uint8_t *data, uint32_t len);
    extern uint32_t sb16_ring_free(void);

    if (!stream_tmp) return;

    uint32_t budget = 32768;
    while (budget > 0 && stream_remaining > 0 && sb16_ring_free() >= 4096) {
        uint32_t rd = (stream_remaining < 4096) ? stream_remaining : 4096;
        int br = vfs_read(stream_node, stream_offset, rd, stream_tmp);
        if (br <= 0) { stream_remaining = 0; break; }

        if (stream_convert) {
            uint32_t samps = (uint32_t)br / stream_bps;
            for (uint32_t si = 0; si < samps; si++) {
                uint8_t s = get_sample_u8(stream_tmp, si, stream_channels, stream_bits);
                sb16_ring_write(&s, 1);
            }
        } else {
            sb16_ring_write(stream_tmp, (uint32_t)br);
        }

        stream_offset += (uint32_t)br;
        stream_remaining -= (uint32_t)br;
        budget -= (uint32_t)br;
    }

    if (stream_remaining == 0) {
        extern void sb16_ring_mark_done(void);
        sb16_ring_mark_done();
    }
}

#define STREAM_BUF_SIZE  32768
#define CONVERT_BUF_SIZE 32768

void wav_play_streaming(struct vfs_node *node, const wav_info_t *info)
{
    if (!node || !info || info->data_size == 0) return;

    uint32_t sample_rate = info->sample_rate;
    uint16_t channels = info->num_channels;
    uint16_t bits = info->bits_per_sample;
    uint32_t bytes_per_sample = (bits / 8) * channels;
    uint32_t total_samples = info->data_size / bytes_per_sample;

    if (total_samples == 0 || bytes_per_sample == 0) return;

    serial_printf("[WAV] Streaming: %d Hz, %d-bit, %d ch, %d samples\n",
                  sample_rate, bits, channels, total_samples);

    if (sb16_is_present()) {
        serial_puts("[WAV] Using hardware audio ring\n");

        int need_convert = (bits != 8 || channels != 1);
        uint8_t *conv_buf = NULL;

        if (need_convert) {
            conv_buf = kmalloc(4096);
            if (!conv_buf) goto fallback;
        }

        extern void sb16_ring_reset(void);
        extern uint32_t sb16_ring_write(const uint8_t *data, uint32_t len);
        extern uint32_t sb16_ring_free(void);
        extern void sb16_ring_mark_done(void);
        extern void sb16_start_async(uint16_t sample_rate);

        sb16_ring_reset();

        stream_node = node;
        stream_offset = info->data_offset;
        stream_remaining = info->data_size;
        stream_bps = bytes_per_sample;
        stream_channels = channels;
        stream_bits = bits;
        stream_convert = need_convert;
        if (stream_tmp) { kfree(stream_tmp); stream_tmp = NULL; }
        stream_tmp = kmalloc(4096);

        {
            extern uint32_t sb16_ring_free(void);
            while (stream_remaining > 0 && sb16_ring_free() >= 4096)
                wav_tick();
        }

        if (!wav_gui_pump_fn) {
            saved_kb_callback = keyboard_get_callback();
            keyboard_set_callback(audio_kb_handler);
        }

        total_bytes = info->data_size;
        progress_bytes = 0;
        paused = 0;
        playing = 1;

        sb16_start_async(sample_rate);

        serial_puts("[WAV] Async playback started\n");

        if (conv_buf) kfree(conv_buf);

        /* In kernel shell mode (no GUI pump), block here and poll wav_tick()
         * until playback finishes, then restore the keyboard callback.
         * Use sti+hlt to sleep until next interrupt so Ctrl+C/P work. */
        if (!wav_gui_pump_fn) {
            extern volatile int shell_interrupted;
            while (playing && !shell_interrupted) {
                wav_tick();
                __asm__ volatile("sti; hlt" ::: "memory");
            }
            if (shell_interrupted) {
                playing = 0;
                paused = 0;
                if (sb16_is_present()) {
                    extern void sb16_stop_playback(void);
                    sb16_stop_playback();
                }
                if (stream_tmp) { kfree(stream_tmp); stream_tmp = NULL; }
                stream_node = NULL;
            }
            if (saved_kb_callback) {
                keyboard_set_callback(saved_kb_callback);
                saved_kb_callback = NULL;
            }
        }
        return;
    }

fallback:

    serial_puts("[WAV] No SB16, falling back to PC speaker\n");

    uint8_t *buf = kmalloc(4096);
    if (!buf) {
        serial_puts("[WAV] Failed to allocate stream buffer\n");
        return;
    }

    uint32_t sample_delay_us = 1000000 / sample_rate;

    outb(PIT_COMMAND, 0xB6);
    pit2_reload(128);
    spk_on();

    playing = 1;

    uint32_t file_offset = info->data_offset;
    uint32_t data_remaining = info->data_size;

    extern volatile int shell_interrupted;
    while (data_remaining > 0 && playing && !shell_interrupted) {
        uint32_t chunk = (data_remaining < 4096) ? data_remaining : 4096;

        int bytes_read = vfs_read(node, file_offset, chunk, buf);
        if (bytes_read <= 0) break;

        uint32_t samples_in_chunk = (uint32_t)bytes_read / bytes_per_sample;
        play_chunk(buf, samples_in_chunk, channels, bits, sample_delay_us);

        file_offset += (uint32_t)bytes_read;
        data_remaining -= (uint32_t)bytes_read;
    }

    spk_off();
    playing = 0;
    kfree(buf);
    serial_puts("[WAV] Playback complete\n");
}

void wav_stop(void)
{
    playing = 0;
    paused = 0;
    speaker_stop();
    if (sb16_is_present()) {
        extern void sb16_stop_playback(void);
        sb16_stop_playback();
    }
    stream_node = NULL;
    stream_remaining = 0;
    if (stream_tmp) { kfree(stream_tmp); stream_tmp = NULL; }
    if (saved_kb_callback) {
        keyboard_set_callback(saved_kb_callback);
        saved_kb_callback = NULL;
    }
}

int wav_is_playing(void)
{
    return playing;
}

void wav_pause(void)
{
    if (!playing || paused) return;
    paused = 1;
    if (sb16_is_present()) {
        sb16_dsp_write(DSP_CMD_STOP_8);  
    }
}

void wav_resume(void)
{
    if (!playing || !paused) return;
    paused = 0;
    if (sb16_is_present()) {
        sb16_dsp_write(DSP_CMD_RESUME_8);  
    }
}

int wav_is_paused(void)
{
    return paused;
}

uint32_t wav_get_progress_bytes(void)
{
    return progress_bytes;
}

uint32_t wav_get_total_bytes(void)
{
    return total_bytes;
}
