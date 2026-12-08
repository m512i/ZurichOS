#ifndef _GUI_CONFIG_H
#define _GUI_CONFIG_H

void gui_config_init(void);
int  gui_config_get_int(const char *key, int def);
int  gui_config_get_str(const char *key, char *out, int max);
void gui_config_set_int(const char *key, int value);
void gui_config_set_str(const char *key, const char *value);
void gui_config_flush(void);

#endif
