#ifndef _STDLIB_H
#define _STDLIB_H

#include <stdint.h>

#ifndef NULL
#define NULL ((void *)0)
#endif

typedef uint32_t size_t;

#define EXIT_SUCCESS 0
#define EXIT_FAILURE 1

void exit(int status) __attribute__((noreturn));
void *malloc(size_t size);
void free(void *ptr);
void *calloc(size_t nmemb, size_t size);
void *realloc(void *ptr, size_t size);
int atoi(const char *str);
long atol(const char *str);
double atof(const char *str);
int abs(int n);
long labs(long n);
char *getenv(const char *name);
int system(const char *command);
char *itoa(int value, char *str, int base);

#endif
