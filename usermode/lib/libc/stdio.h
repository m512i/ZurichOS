#ifndef _STDIO_H
#define _STDIO_H

#include <stdint.h>

#ifndef NULL
#define NULL ((void *)0)
#endif

typedef uint32_t size_t;

#define EOF (-1)

void printf(const char *fmt, ...);
int puts(const char *str);
int putchar(int c);
int getchar(void);
char *gets(char *buf, int size);
int sprintf(char *buf, const char *fmt, ...);
int fputs(const char *str, int fd);
int fprintf(int fd, const char *fmt, ...);

#endif
