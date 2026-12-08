/*
 * Sound Blaster 16 Driver
 * Based on Tilck OS's proven SB16 implementation.
 *
 * Uses DMA channel 1 for 8-bit transfers.
 * 64KB DMA buffer split into two 32KB slots.
 * Auto-init DMA loops over full buffer; DSP auto-init fires IRQ per slot.
 * ISR pauses playback if next slot has no data (prevents stale replay).
 *
 * Default IRQ 5 (vector 37), base I/O port 0x220.
 */

#include <drivers/sb16.h>
#include <drivers/ac97.h>
#include <drivers/serial.h>
#include <drivers/keyboard.h>
#include <kernel/kernel.h>
#include <mm/heap.h>
#include <arch/x86/idt.h>
#include <apic/lapic.h>
#include <mm/pmm.h>
#include <mm/vmm.h>
#include <string.h>


#define DMA1_MASK_REG       0x0A
#define DMA1_MODE_REG       0x0B
#define DMA1_CLEAR_FF       0x0C
#define DMA1_CH1_ADDR       0x02
#define DMA1_CH1_COUNT      0x03
#define DMA1_CH1_PAGE       0x83


/* Two smaller slots keep streaming audio latency low enough for video. */
#define SLOT_SIZE       8192
#define DMA_BUF_SIZE    (SLOT_SIZE * 2)
#define DMA_BUF_PHYS    0x10000

static volatile int sb16_present = 0;


static volatile int sb16_playing = 0;
static volatile int have_slot[2];
static volatile int current_slot;
static volatile int slot_done;

static int sb16_volume = 100;
static int sb16_muted = 0;


static uint8_t *dma_buf = NULL;
static uint32_t dma_buf_phys = 0;


#define PCM_RING_SIZE  (256 * 1024)
static uint8_t *pcm_ring = NULL;
static volatile uint32_t pcm_wr;
static volatile uint32_t pcm_rd;
static volatile int pcm_finished;



static void dsp_write(uint8_t value)
{
    for (int i = 0; i < 1000; i++) {
        if (!(inb(SB16_WRITE_STATUS) & 0x80)) {
            outb(SB16_WRITE, value);
            return;
        }
        inb(0x80);
    }
}

static uint8_t dsp_read(void)
{
    for (int i = 0; i < 1000; i++) {
        if (inb(SB16_READ_STATUS) & 0x80)
            return inb(SB16_READ);
        inb(0x80);
    }
    return 0xFF;
}

static int dsp_reset(void)
{
    outb(SB16_RESET, 1);
    for (int i = 0; i < 10; i++) inb(0x80);
    outb(SB16_RESET, 0);

    for (int i = 0; i < 100; i++) {
        if (inb(SB16_READ_STATUS) & 0x80) {
            if (inb(SB16_READ) == 0xAA)
                return 0;
        }
        for (int j = 0; j < 10; j++) inb(0x80);
    }
    return -1;
}

static void dsp_pause(void)
{
    dsp_write(DSP_CMD_STOP_8);
}

static void dma_program(void)
{
    uint8_t page = (dma_buf_phys >> 16) & 0xFF;
    uint16_t offset = dma_buf_phys & 0xFFFF;
    uint16_t count = DMA_BUF_SIZE - 1;

    outb(DMA1_MASK_REG, 0x05);
    outb(DMA1_CLEAR_FF, 0x00);

    outb(DMA1_MODE_REG, 0x59);
    outb(DMA1_CH1_PAGE, page);
    outb(DMA1_CH1_ADDR, (uint8_t)(offset & 0xFF));
    outb(DMA1_CH1_ADDR, (uint8_t)(offset >> 8));
    outb(DMA1_CH1_COUNT, (uint8_t)(count & 0xFF));
    outb(DMA1_CH1_COUNT, (uint8_t)(count >> 8));
    outb(DMA1_MASK_REG, 0x01);
}

static void dsp_program(uint16_t sample_rate)
{

    dsp_write(DSP_CMD_SET_RATE);
    dsp_write((uint8_t)(sample_rate >> 8));
    dsp_write((uint8_t)(sample_rate & 0xFF));


    dsp_write(DSP_CMD_PLAY_8_AUTO);
    dsp_write(DSP_MODE_MONO_UNSIGNED);


    uint16_t cnt = SLOT_SIZE - 1;
    dsp_write((uint8_t)(cnt & 0xFF));
    dsp_write((uint8_t)(cnt >> 8));
}

static int sb16_fill_slot(int slot)
{
    if (!pcm_ring)
        return 0;

    uint32_t avail = pcm_wr - pcm_rd;
    if (avail == 0)
        return 0;

    uint32_t to_copy = (avail < SLOT_SIZE) ? avail : SLOT_SIZE;
    uint8_t *dst = dma_buf + slot * SLOT_SIZE;
    uint32_t rpos = pcm_rd % PCM_RING_SIZE;

    if (rpos + to_copy <= PCM_RING_SIZE) {
        memcpy(dst, pcm_ring + rpos, to_copy);
    } else {
        uint32_t first = PCM_RING_SIZE - rpos;
        memcpy(dst, pcm_ring + rpos, first);
        memcpy(dst + first, pcm_ring, to_copy - first);
    }
    if (to_copy < SLOT_SIZE)
        memset(dst + to_copy, 128, SLOT_SIZE - to_copy);

    pcm_rd += to_copy;
    return 1;
}

static void sb16_isr(registers_t *regs)
{
    (void)regs;

    inb(SB16_ACK_8);

    int finished_slot = current_slot;
    have_slot[finished_slot] = 0;
    current_slot ^= 1;

    if (sb16_fill_slot(finished_slot))
        have_slot[finished_slot] = 1;

    if (!have_slot[current_slot] && sb16_fill_slot(current_slot))
        have_slot[current_slot] = 1;

    if (!have_slot[current_slot]) {
        dsp_pause();
        sb16_playing = 0;
    }

    slot_done = 1;
    /* The common IRQ dispatcher (irq_handler) sends the LAPIC/IOAPIC EOI
     * (or the PIC EOI when APIC mode is off).  Do not send a second one
     * here: a duplicate EOI can acknowledge an unrelated in-service IRQ. */
}

int sb16_init(void)
{
    serial_puts("[SB16] Initializing Sound Blaster 16...\n");

    if (dsp_reset() != 0) {
        serial_puts("[SB16] DSP not found\n");
        return -1;
    }

    dsp_write(DSP_CMD_GET_VERSION);
    uint8_t major = dsp_read();
    uint8_t minor = dsp_read();
    serial_printf("[SB16] DSP version: %d.%d\n", major, minor);

    if (major < 4) {
        serial_puts("[SB16] Need DSP version >= 4.0\n");
        return -1;
    }

    dma_buf_phys = DMA_BUF_PHYS;
    dma_buf = (uint8_t *)0xC8000000;
    for (uint32_t i = 0; i < DMA_BUF_SIZE; i += 4096) {
        vmm_map_page((uint32_t)dma_buf + i, dma_buf_phys + i, PAGE_KERNEL);
    }
    memset(dma_buf, 128, DMA_BUF_SIZE);

    dsp_write(DSP_CMD_SPEAKER_ON);
    outb(SB16_MIXER_ADDR, 0x22);
    outb(SB16_MIXER_DATA, 0xFF);
    outb(SB16_MIXER_ADDR, 0x04);
    outb(SB16_MIXER_DATA, 0xFF);

    register_interrupt_handler(SB16_IRQ_VECTOR, sb16_isr);
    outb(SB16_MIXER_ADDR, 0x80);
    outb(SB16_MIXER_DATA, 0x02);

    sb16_present = 1;
    serial_puts("[SB16] Initialized successfully\n");
    return 0;
}

int sb16_is_present(void) { return sb16_present || ac97_is_present(); }

void sb16_stop(void)
{
    if (!sb16_present) return;
    dsp_pause();
    sb16_playing = 0;
}

static void pcm_ring_ensure(void)
{
    if (!pcm_ring)
        pcm_ring = (uint8_t *)kmalloc(PCM_RING_SIZE);
}

void sb16_ring_reset(void)
{
    if (ac97_is_present()) {
        ac97_ring_reset();
        return;
    }
    pcm_ring_ensure();
    pcm_wr = 0;
    pcm_rd = 0;
    pcm_finished = 0;
}

uint32_t sb16_ring_write(const uint8_t *data, uint32_t len)
{
    if (ac97_is_present())
        return ac97_ring_write(data, len);

    uint32_t space = PCM_RING_SIZE - (pcm_wr - pcm_rd);
    if (len > space) len = space;

    int volume = sb16_muted ? 0 : sb16_volume;
    for (uint32_t i = 0; i < len; i++) {
        uint8_t sample = data[i];
        if (volume != 100) {
            int scaled = 128 + (((int)sample - 128) * volume) / 100;
            if (scaled < 0) scaled = 0;
            if (scaled > 255) scaled = 255;
            sample = (uint8_t)scaled;
        }
        pcm_ring[(pcm_wr + i) % PCM_RING_SIZE] = sample;
    }
    pcm_wr += len;
    return len;
}

void sb16_set_volume(int percent)
{
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;
    sb16_volume = percent;

    if (ac97_is_present())
        ac97_set_volume(percent);

    if (sb16_present) {
        int level = (percent * 15) / 100;
        uint8_t mix = (uint8_t)((level << 4) | level);
        outb(SB16_MIXER_ADDR, 0x22);
        outb(SB16_MIXER_DATA, mix);
        outb(SB16_MIXER_ADDR, 0x04);
        outb(SB16_MIXER_DATA, mix);
    }
}

int sb16_get_volume(void)
{
    return sb16_volume;
}

void sb16_set_muted(int muted)
{
    sb16_muted = muted ? 1 : 0;

    if (ac97_is_present())
        ac97_set_volume(sb16_muted ? 0 : sb16_volume);

    if (sb16_present) {
        int level = sb16_muted ? 0 : (sb16_volume * 15) / 100;
        outb(SB16_MIXER_ADDR, 0x22);
        outb(SB16_MIXER_DATA, (uint8_t)((level << 4) | level));
    }
}

int sb16_get_muted(void)
{
    return sb16_muted;
}


uint32_t sb16_ring_free(void)
{
    if (ac97_is_present())
        return ac97_ring_free();
    return PCM_RING_SIZE - (pcm_wr - pcm_rd);
}


void sb16_ring_mark_done(void)
{
    if (ac97_is_present()) {
        ac97_ring_mark_done();
        return;
    }
    pcm_finished = 1;
}


void sb16_start_async(uint16_t sample_rate)
{
    if (ac97_is_present()) {
        ac97_start(sample_rate);
        return;
    }

    for (int s = 0; s < 2; s++) {
        uint8_t *dst = dma_buf + s * SLOT_SIZE;
        uint32_t avail = pcm_wr - pcm_rd;
        if (avail > 0) {
            uint32_t to_copy = (avail < SLOT_SIZE) ? avail : SLOT_SIZE;
            uint32_t rpos = pcm_rd % PCM_RING_SIZE;
            if (rpos + to_copy <= PCM_RING_SIZE) {
                memcpy(dst, pcm_ring + rpos, to_copy);
            } else {
                uint32_t first = PCM_RING_SIZE - rpos;
                memcpy(dst, pcm_ring + rpos, first);
                memcpy(dst + first, pcm_ring, to_copy - first);
            }
            if (to_copy < SLOT_SIZE)
                memset(dst + to_copy, 128, SLOT_SIZE - to_copy);
            pcm_rd += to_copy;
            have_slot[s] = 1;
        } else {
            memset(dst, 128, SLOT_SIZE);
            have_slot[s] = 0;
        }
    }

    current_slot = 0;
    slot_done = 0;
    sb16_playing = 1;

    dma_program();
    dsp_program(sample_rate);
}

int sb16_playback_finished(void)
{
    if (ac97_is_present())
        return ac97_playback_finished();
    return pcm_finished && !sb16_playing;
}

void sb16_stop_playback(void)
{
    if (ac97_is_present()) {
        ac97_stop();
        return;
    }
    dsp_pause();
    sb16_playing = 0;
    pcm_finished = 1;
}
