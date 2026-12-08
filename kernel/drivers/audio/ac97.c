/* Intel 82801AA AC'97 controller (QEMU AC97 device)
 *
 * Output path: u8 mono source ring -> 48 kHz S16 stereo DMA ring.
 * The AC'97 bus-master engine has no auto-init mode, so the 32-entry BDL is
 * used as a ring: when the current LVI gets close to CIV, the next eight
 * descriptors are refreshed and LVI is advanced.
 */

#include <drivers/ac97.h>
#include <kernel/kernel.h>
#include <drivers/pci.h>
#include <drivers/sb16.h>
#include <drivers/pit.h>
#include <drivers/serial.h>
#include <mm/pmm.h>
#include <mm/vmm.h>
#include <mm/heap.h>
#include <string.h>

#define AC97_VENDOR_ID 0x8086
#define AC97_DEVICE_ID 0x2415

#define AC97_RATE        48000
#define AC97_BDL_COUNT   32
#define AC97_BUF_BYTES   4096
#define AC97_BUF_SAMPLES (AC97_BUF_BYTES / 4)   /* S16 stereo frames */
#define AC97_SRC_RING    (256 * 1024)
#define AC97_DMA_VBASE   0xCA000000

/* Native Audio Mixer (NAM) registers */
#define AC97_RESET       0x00
#define AC97_MASTER_VOL  0x02
#define AC97_PCM_OUT_VOL 0x18
#define AC97_POWERDOWN   0x26
#define AC97_EXT_AUDIO   0x2A
#define AC97_PCM_RATE    0x2C

/* Native Audio Bus Master (NABM), PCM-out channel */
#define AC97_PO_BDBAR    0x10
#define AC97_PO_CIV      0x14
#define AC97_PO_LVI      0x15
#define AC97_PO_SR       0x16
#define AC97_PO_PICB     0x18
#define AC97_PO_PIV      0x1A
#define AC97_PO_CR       0x1B

#define AC97_CR_RPBM     0x01
#define AC97_CR_RR       0x02

typedef struct __attribute__((packed)) {
    uint32_t addr;
    uint16_t samples;
    uint16_t flags;
} ac97_bd_t;

static int ac97_present = 0;
static uint16_t ac97_nam = 0;
static uint16_t ac97_nabm = 0;

static ac97_bd_t *bdl = NULL;
static uint32_t bdl_phys = 0;
static uint8_t *buffers[AC97_BDL_COUNT];
static uint32_t buffer_phys[AC97_BDL_COUNT];

static uint8_t *src_ring = NULL;
static uint32_t src_wr = 0;
static uint32_t src_rd = 0;
static uint32_t src_rate = 22050;
static uint32_t src_frac = 0;

static int running = 0;
static int finished = 0;
static int start_logged = 0;
static uint8_t lvi = 0;

static uint32_t dma_next = AC97_DMA_VBASE;

static void *ac97_dma_alloc(uint32_t *out_phys)
{
    uint32_t phys = pmm_alloc_frame();
    if (!phys)
        return NULL;

    uint32_t virt = dma_next;
    dma_next += 0x1000;
    vmm_map_page(virt, phys, PAGE_PRESENT | PAGE_WRITE);

    *out_phys = phys;
    return (void *)virt;
}

static void ac97_mix_write(uint16_t reg, uint16_t value)
{
    outw(ac97_nam + reg, value);
}

static void ac97_fill_entry(uint32_t idx)
{
    int16_t *dst = (int16_t *)buffers[idx];

    for (uint32_t i = 0; i < AC97_BUF_SAMPLES; i++) {
        int sample = 128;

        if (src_rd < src_wr)
            sample = src_ring[src_rd % AC97_SRC_RING];

        int s = (sample - 128) * 256;
        if (s > 32767) s = 32767;
        if (s < -32768) s = -32768;

        dst[i * 2] = (int16_t)s;
        dst[i * 2 + 1] = (int16_t)s;

        if (src_rd < src_wr) {
            src_frac += src_rate;
            while (src_frac >= AC97_RATE) {
                src_frac -= AC97_RATE;
                if (src_rd < src_wr)
                    src_rd++;
            }
        }
    }

    bdl[idx].addr = buffer_phys[idx];
    bdl[idx].samples = AC97_BUF_BYTES / 2;
    bdl[idx].flags = 0;
}

int ac97_init(void)
{
    pci_device_t *dev = pci_find_device(AC97_VENDOR_ID, AC97_DEVICE_ID);
    if (!dev) {
        serial_puts("[AC97] Device not found\n");
        return -1;
    }

    pci_enable_io_space(dev);
    pci_enable_bus_mastering(dev);

    ac97_nam = (uint16_t)(dev->bar[0] & ~3u);
    ac97_nabm = (uint16_t)(dev->bar[1] & ~3u);
    if (!ac97_nam || !ac97_nabm) {
        serial_puts("[AC97] Invalid BARs\n");
        return -1;
    }

    src_ring = (uint8_t *)kmalloc(AC97_SRC_RING);
    if (!src_ring) {
        serial_puts("[AC97] Source ring allocation failed\n");
        return -1;
    }
    memset(src_ring, 128, AC97_SRC_RING);

    bdl = (ac97_bd_t *)ac97_dma_alloc(&bdl_phys);
    if (!bdl) {
        serial_puts("[AC97] BDL allocation failed\n");
        return -1;
    }
    memset(bdl, 0, 0x1000);

    for (int i = 0; i < AC97_BDL_COUNT; i++) {
        buffers[i] = (uint8_t *)ac97_dma_alloc(&buffer_phys[i]);
        if (!buffers[i]) {
            serial_puts("[AC97] Buffer allocation failed\n");
            return -1;
        }
        memset(buffers[i], 0, AC97_BUF_BYTES);
    }

    /* Cold reset then variable rate audio. */
    ac97_mix_write(AC97_RESET, 0x0000);
    pit_sleep_ms(20);
    ac97_mix_write(AC97_EXT_AUDIO, 0x0001);      /* VRA */
    ac97_mix_write(AC97_PCM_RATE, AC97_RATE);
    ac97_mix_write(AC97_MASTER_VOL, 0x0000);     /* unmute, max */
    ac97_mix_write(AC97_PCM_OUT_VOL, 0x0000);    /* unmute, max */
    ac97_mix_write(AC97_POWERDOWN, 0x0000);      /* D0 */

    ac97_present = 1;
    serial_printf("[AC97] Initialized (NAM=%x NABM=%x, %d Hz S16 stereo)\n",
                  ac97_nam, ac97_nabm, AC97_RATE);
    return 0;
}

int ac97_is_present(void)
{
    return ac97_present;
}

void ac97_set_volume(int percent)
{
    if (!ac97_present)
        return;
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;

    int level = ((100 - percent) * 31) / 100;
    uint16_t value = (uint16_t)((level << 8) | level);
    if (percent == 0)
        value |= 0x8000;
    ac97_mix_write(AC97_PCM_OUT_VOL, value);
}

void ac97_ring_reset(void)
{
    src_wr = 0;
    src_rd = 0;
    src_frac = 0;
    finished = 0;
    running = 0;
    start_logged = 0;
    if (ac97_present)
        outb(ac97_nabm + AC97_PO_CR, AC97_CR_RR);
}

uint32_t ac97_ring_write(const uint8_t *data, uint32_t len)
{
    uint32_t space = AC97_SRC_RING - (src_wr - src_rd);
    if (len > space)
        len = space;

    for (uint32_t i = 0; i < len; i++)
        src_ring[(src_wr + i) % AC97_SRC_RING] = data[i];

    src_wr += len;
    return len;
}

uint32_t ac97_ring_free(void)
{
    return AC97_SRC_RING - (src_wr - src_rd);
}

uint32_t ac97_playback_ms(void)
{
    if (!ac97_present || !running || !src_rate)
        return 0;

    uint8_t civ = inb(ac97_nabm + AC97_PO_CIV);
    uint8_t hw_lvi = inb(ac97_nabm + AC97_PO_LVI);
    uint16_t picb = inw(ac97_nabm + AC97_PO_PICB);

    uint32_t queued_frames = ((hw_lvi - civ) & (AC97_BDL_COUNT - 1)) *
                             AC97_BUF_SAMPLES;
    if (picb <= AC97_BUF_SAMPLES)
        queued_frames += picb / 2;

    uint32_t queued_src = (queued_frames * src_rate) / AC97_RATE;
    uint32_t played_src = src_rd > queued_src ? src_rd - queued_src : 0;
    return (uint32_t)(((uint64_t)played_src * 1000) / src_rate);
}

void ac97_ring_mark_done(void)
{
    finished = 1;
}

void ac97_start(uint16_t rate)
{
    if (!ac97_present)
        return;

    src_rate = rate ? rate : 48000;
    if (src_rate < 4000 || src_rate > 48000)
        src_rate = 48000;
    src_frac = 0;

    outb(ac97_nabm + AC97_PO_CR, AC97_CR_RR);
    for (volatile int i = 0; i < 1000; i++);

    for (int i = 0; i < AC97_BDL_COUNT; i++)
        ac97_fill_entry((uint32_t)i);

    outl(ac97_nabm + AC97_PO_BDBAR, bdl_phys);
    lvi = AC97_BDL_COUNT - 1;
    outb(ac97_nabm + AC97_PO_LVI, lvi);
    outb(ac97_nabm + AC97_PO_CR, AC97_CR_RPBM);
    running = 1;

    if (!start_logged) {
        start_logged = 1;
        serial_printf("[AC97] streaming %d Hz source -> 48000 Hz\n", src_rate);
    }
}

void ac97_tick(void)
{
    if (!ac97_present || !running)
        return;

    if (inw(ac97_nabm + AC97_PO_SR) & 0x01) {
        static int restarts = 0;
        if (restarts < 12) {
            serial_printf("[AC97] underrun t=%u level=%u\n",
                          (uint32_t)pit_get_uptime_ms(),
                          (uint32_t)(src_wr - src_rd));
        }
        restarts++;
        ac97_start((uint16_t)src_rate);
        return;
    }

    uint8_t civ = inb(ac97_nabm + AC97_PO_CIV);

    if (((lvi - civ) & (AC97_BDL_COUNT - 1)) < 8) {
        for (int i = 1; i <= 8; i++) {
            uint32_t idx = (lvi + i) & (AC97_BDL_COUNT - 1);
            ac97_fill_entry(idx);
        }
        lvi = (lvi + 8) & (AC97_BDL_COUNT - 1);
        outb(ac97_nabm + AC97_PO_LVI, lvi);
    }
}

int ac97_playback_finished(void)
{
    return finished && (src_rd >= src_wr);
}

void ac97_stop(void)
{
    if (!ac97_present)
        return;
    running = 0;
    outb(ac97_nabm + AC97_PO_CR, 0);
}
