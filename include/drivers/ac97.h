/* Intel 82801AA AC'97 audio */
#ifndef _DRIVERS_AC97_H
#define _DRIVERS_AC97_H

#include <stdint.h>

int ac97_init(void);
int ac97_is_present(void);
void ac97_set_volume(int percent);
uint32_t ac97_playback_ms(void);

void ac97_ring_reset(void);
uint32_t ac97_ring_write(const uint8_t *data, uint32_t len);
uint32_t ac97_ring_free(void);
void ac97_ring_mark_done(void);
void ac97_start(uint16_t rate);
void ac97_tick(void);
int ac97_playback_finished(void);
void ac97_stop(void);

#endif
