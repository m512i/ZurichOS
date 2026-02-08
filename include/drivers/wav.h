#ifndef _DRIVERS_WAV_H
#define _DRIVERS_WAV_H

#include <stdint.h>


typedef struct {
    char     riff_id[4];        
    uint32_t file_size;         
    char     wave_id[4];        
} __attribute__((packed)) wav_riff_header_t;

typedef struct {
    char     chunk_id[4];       
    uint32_t chunk_size;        
    uint16_t audio_format;      
    uint16_t num_channels;      
    uint32_t sample_rate;       
    uint32_t byte_rate;         
    uint16_t block_align;       
    uint16_t bits_per_sample;   
} __attribute__((packed)) wav_fmt_chunk_t;

typedef struct {
    char     chunk_id[4];       
    uint32_t chunk_size;        
} __attribute__((packed)) wav_data_chunk_t;


typedef struct {
    uint16_t audio_format;
    uint16_t num_channels;
    uint32_t sample_rate;
    uint16_t bits_per_sample;
    uint32_t data_size;
    uint32_t data_offset;       
} wav_info_t;


int wav_parse_header(const uint8_t *data, uint32_t size, wav_info_t *info);


void wav_play_pcm(const uint8_t *data, const wav_info_t *info);


struct vfs_node;
void wav_play_streaming(struct vfs_node *node, const wav_info_t *info);


void wav_stop(void);


void wav_pause(void);
void wav_resume(void);
int wav_is_paused(void);


int wav_is_playing(void);


void wav_tick(void);


uint32_t wav_get_progress_bytes(void);
uint32_t wav_get_total_bytes(void);


void wav_set_gui_pump(void (*fn)(void));

#endif
