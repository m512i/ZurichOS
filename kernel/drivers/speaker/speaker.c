/* PC Speaker Driver
 * Uses PIT Channel 2 to generate square waves.
 *
 * The actual port I/O runs in Ring 1 through the driver isolation domain.
 * The wrappers below are deliberately tiny and touch no globals, so they are
 * safe to execute with CPL=1 against user-mapped kernel text.
 */

#include <drivers/speaker.h>
#include <drivers/pit.h>
#include <drivers/isolation.h>
#include <drivers/serial.h>
#include <kernel/kernel.h>

#define PIT_FREQUENCY   1193182

#define PIT_CHANNEL2    0x42
#define PIT_COMMAND     0x43
#define SPEAKER_PORT    0x61

static driver_domain_t *speaker_domain = NULL;

static void speaker_play_raw(uint32_t frequency)
{
    if (frequency == 0) {
        uint8_t tmp = inb(SPEAKER_PORT);
        outb(SPEAKER_PORT, tmp & 0xFC);
        return;
    }

    uint32_t divisor = PIT_FREQUENCY / frequency;
    if (divisor > 65535) divisor = 65535;
    if (divisor < 1) divisor = 1;

    outb(PIT_COMMAND, 0xB6);
    outb(PIT_CHANNEL2, (uint8_t)(divisor & 0xFF));
    outb(PIT_CHANNEL2, (uint8_t)((divisor >> 8) & 0xFF));

    uint8_t tmp = inb(SPEAKER_PORT);
    outb(SPEAKER_PORT, tmp | 0x03);
}

static void speaker_stop_raw(void)
{
    uint8_t tmp = inb(SPEAKER_PORT);
    outb(SPEAKER_PORT, tmp & 0xFC);
}

static void delay_ms_raw(uint32_t ms)
{
    for (uint32_t i = 0; i < ms; i++) {
        for (volatile uint32_t j = 0; j < 1000; j++) {
            inb(0x80);
        }
    }
}

static void speaker_beep_raw(uint32_t frequency, uint32_t duration_ms)
{
    speaker_play_raw(frequency);
    delay_ms_raw(duration_ms);
    speaker_stop_raw();
}

static int __attribute__((no_stack_protector))
speaker_play_domain(void *arg)
{
    speaker_play_raw((uint32_t)arg);
    return 0;
}

static int __attribute__((no_stack_protector))
speaker_stop_domain(void *arg)
{
    (void)arg;
    speaker_stop_raw();
    return 0;
}

static int __attribute__((no_stack_protector))
speaker_beep_domain(void *arg)
{
    uint32_t v = (uint32_t)arg;
    speaker_beep_raw(v >> 16, v & 0xFFFF);
    return 0;
}

void speaker_init(void)
{
    if (speaker_domain) return;

    speaker_domain = driver_domain_create("pc-speaker", DRIVER_ISOLATION_RING1);
    if (speaker_domain) {
        driver_domain_allow_port(speaker_domain, PIT_CHANNEL2, 2); /* 0x42-0x43 */
        driver_domain_allow_single_port(speaker_domain, SPEAKER_PORT);
        driver_domain_allow_single_port(speaker_domain, 0x80);
        serial_puts("[SPEAKER] Running in Ring 1 (I/O ports 0x42,0x43,0x61,0x80)\n");
    } else {
        serial_puts("[SPEAKER] Ring 1 domain unavailable, using Ring 0\n");
    }
}

void speaker_play(uint32_t frequency)
{
    if (speaker_domain) {
        driver_domain_exec(speaker_domain, speaker_play_domain,
                           (void *)frequency);
    } else {
        speaker_play_raw(frequency);
    }
}

void speaker_stop(void)
{
    if (speaker_domain) {
        driver_domain_exec(speaker_domain, speaker_stop_domain, NULL);
    } else {
        speaker_stop_raw();
    }
}

void speaker_beep(uint32_t frequency, uint32_t duration_ms)
{
    if (frequency > 0xFFFF) frequency = 0xFFFF;
    if (duration_ms > 0xFFFF) duration_ms = 0xFFFF;
    uint32_t packed = (frequency << 16) | duration_ms;

    if (speaker_domain) {
        driver_domain_exec(speaker_domain, speaker_beep_domain, (void *)packed);
    } else {
        speaker_beep_raw(frequency, duration_ms);
    }
}

void speaker_beep_default(void)
{
    speaker_beep(440, 200);
}
