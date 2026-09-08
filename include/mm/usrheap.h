#ifndef _MM_USRHEAP_H
#define _MM_USRHEAP_H

#include <stdint.h>

void usrheap_raise(uint32_t top);
uint32_t usrheap_current(void);
int32_t usrheap_brk(uint32_t addr);

#endif