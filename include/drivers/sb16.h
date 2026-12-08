/* Sound Blaster 16 Driver
 * ISA DMA-based PCM audio playback
 */

#ifndef _DRIVERS_SB16_H
#define _DRIVERS_SB16_H

#include <stdint.h>


#define SB16_BASE       0x220
#define SB16_RESET      (SB16_BASE + 0x06)
#define SB16_READ       (SB16_BASE + 0x0A)
#define SB16_WRITE      (SB16_BASE + 0x0C)
#define SB16_WRITE_STATUS (SB16_BASE + 0x0C)
#define SB16_READ_STATUS  (SB16_BASE + 0x0E)
#define SB16_ACK_8      (SB16_BASE + 0x0E)
#define SB16_ACK_16     (SB16_BASE + 0x0F)
#define SB16_MIXER_ADDR (SB16_BASE + 0x04)
#define SB16_MIXER_DATA (SB16_BASE + 0x05)


#define DSP_CMD_SET_TIME_CONST  0x40
#define DSP_CMD_SET_RATE        0x41
#define DSP_CMD_SPEAKER_ON      0xD1
#define DSP_CMD_SPEAKER_OFF     0xD3
#define DSP_CMD_STOP_8          0xD0
#define DSP_CMD_RESUME_8        0xD4
#define DSP_CMD_GET_VERSION     0xE1


#define DSP_CMD_PLAY_8          0xC0

#define DSP_CMD_PLAY_8_AUTO     0xC6


#define DSP_MODE_MONO_UNSIGNED  0x00
#define DSP_MODE_STEREO         0x20
#define DSP_MODE_SIGNED         0x10


#define SB16_IRQ        5
#define SB16_IRQ_VECTOR 37


#define SB16_DMA_CHANNEL 1


int sb16_init(void);


int sb16_play_8bit(const uint8_t *data, uint32_t length, uint16_t sample_rate);


int sb16_stream_start(uint16_t sample_rate);
int sb16_stream_feed(const uint8_t *data, uint32_t length);
void sb16_stream_finish(void);

/* Actual ring-buffer API implemented by sb16.c */
void sb16_ring_reset(void);
uint32_t sb16_ring_write(const uint8_t *data, uint32_t len);
uint32_t sb16_ring_free(void);
void sb16_ring_mark_done(void);
void sb16_start_async(uint16_t sample_rate);
int sb16_playback_finished(void);
void sb16_stop_playback(void);

void sb16_set_volume(int percent);
int sb16_get_volume(void);
void sb16_set_muted(int muted);
int sb16_get_muted(void);


int sb16_is_present(void);


void sb16_stop(void);


void sb16_irq_handler(void);

#endif
