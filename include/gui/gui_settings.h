#ifndef _GUI_SETTINGS_H
#define _GUI_SETTINGS_H

#include <stdint.h>

#define GUI_ACCENT_COUNT 6

typedef struct {
    int accent_index;
    int snap_icons;
    int show_desktop_icons;
    int icon_labels;
    int wallpaper_mode;
    int clock_24h;
    int show_uptime;
    int taskbar_labels;
    int shadows;
    int audio_volume;
    int audio_muted;
} gui_settings_t;

void gui_settings_init(void);
gui_settings_t *gui_settings_get(void);
void gui_settings_save(void);
void gui_settings_apply(void);

uint32_t gui_accent_color(void);
uint32_t gui_accent_hi_color(void);

int gui_audio_volume(void);
void gui_audio_set_volume(int percent);
int gui_audio_muted(void);
void gui_audio_set_muted(int muted);
void gui_audio_commit(void);
int gui_audio_popup_create(void);

int gui_settings_create(void);

#endif
