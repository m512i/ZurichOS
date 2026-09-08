#ifndef _BROWSER_BROWSER_H
#define _BROWSER_BROWSER_H

#include <stdint.h>

int gui_browser_create(void);

void browser_navigate(int win_id, const char *url);

#endif
