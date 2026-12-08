/* Audio streaming syscalls
 * Feed raw 8-bit unsigned mono PCM into the SB16 ring buffer.
 */

#include <syscall/syscall_internal.h>
#include <drivers/sb16.h>
#include <drivers/ac97.h>
#include <drivers/pit.h>
#include <drivers/serial.h>

int32_t sys_audio_stream_start(uint32_t rate, uint32_t arg1, uint32_t arg2,
                               uint32_t arg3, uint32_t arg4)
{
    (void)arg2; (void)arg3; (void)arg4;
    if (!sb16_is_present()) return -1;
    if (rate < 4000 || rate > 48000) return -22;

    /* arg1 == 0: reset the ring so the caller can pre-fill it.
     * arg1 == 1: start DMA using the data already buffered.
     * Starting only after the buffer has audio avoids the first IRQ
     * finding the next slot empty and pausing playback immediately. */
    if (arg1 & 1)
        sb16_start_async((uint16_t)rate);
    else
        sb16_ring_reset();
    return 0;
}

int32_t sys_audio_stream_feed(uint32_t buf, uint32_t len, uint32_t arg2,
                              uint32_t arg3, uint32_t arg4)
{
    (void)arg2; (void)arg3; (void)arg4;
    if (!sb16_is_present()) return -1;
    if (len == 0) return 0;
    if (!validate_user_ptr(buf, len)) return -14;

    const uint8_t *p = (const uint8_t *)buf;
    uint32_t left = len;
    int spins = 0;
    while (left > 0) {
        uint32_t n = sb16_ring_write(p, left);
        p += n;
        left -= n;
        if (left > 0) {
            if (++spins > 50)
                break;
            pit_sleep_ms(2);
        }
    }
    return (int32_t)len;
}

int32_t sys_audio_stream_stop(uint32_t arg0, uint32_t arg1, uint32_t arg2,
                              uint32_t arg3, uint32_t arg4)
{
    (void)arg0; (void)arg1; (void)arg2; (void)arg3; (void)arg4;
    if (!sb16_is_present()) return 0;
    sb16_ring_mark_done();
    sb16_stop_playback();
    return 0;
}

int32_t sys_audio_stream_free(uint32_t arg0, uint32_t arg1, uint32_t arg2,
                              uint32_t arg3, uint32_t arg4)
{
    (void)arg0; (void)arg1; (void)arg2; (void)arg3; (void)arg4;
    if (!sb16_is_present()) return 0;
    return (int32_t)sb16_ring_free();
}

int32_t sys_audio_stream_pos(uint32_t arg0, uint32_t arg1, uint32_t arg2,
                             uint32_t arg3, uint32_t arg4)
{
    (void)arg0; (void)arg1; (void)arg2; (void)arg3; (void)arg4;
    if (!ac97_is_present()) return 0;
    return (int32_t)ac97_playback_ms();
}
