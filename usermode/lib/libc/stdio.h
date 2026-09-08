#ifndef _STDIO_H
#define _STDIO_H

#include <stdint.h>

#ifndef NULL
#define NULL ((void *)0)
#endif

#ifndef _ZOS_SIZE_T
#define _ZOS_SIZE_T
typedef uint32_t size_t;
#endif

#ifndef _ZOS_OFF_T
#define _ZOS_OFF_T
typedef int32_t off_t;
#endif

#define EOF (-1)

typedef struct _IO_FILE {
    int fd;
    int flags;
    int eof;
    int error;
} FILE;

extern FILE stdin_file, stdout_file, stderr_file;
#define stdin  (&stdin_file)
#define stdout (&stdout_file)
#define stderr (&stderr_file)

#ifndef SEEK_SET
#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2
#endif

void printf(const char *fmt, ...);
int puts(const char *str);
int putchar(int c);
int getchar(void);
char *gets(char *buf, int size);
int sprintf(char *buf, const char *fmt, ...);
int snprintf(char *buf, size_t size, const char *fmt, ...);
int vsnprintf(char *buf, size_t size, const char *fmt, __builtin_va_list args);
int vsprintf(char *buf, const char *fmt, __builtin_va_list args);
int vprintf(const char *fmt, __builtin_va_list args);
int vfprintf(FILE *stream, const char *fmt, __builtin_va_list args);
int fputs(const char *str, FILE *stream);
int fprintf(FILE *stream, const char *fmt, ...);
int fputc(int c, FILE *stream);
int fgetc(FILE *stream);
int fflush(FILE *stream);
int fseek(FILE *stream, long offset, int whence);
long ftell(FILE *stream);
int remove(const char *path);
int rename(const char *oldpath, const char *newpath);
FILE *fopen(const char *path, const char *mode);
int fclose(FILE *stream);
size_t fread(void *ptr, size_t size, size_t nmemb, FILE *stream);
size_t fwrite(const void *ptr, size_t size, size_t nmemb, FILE *stream);
int sscanf(const char *str, const char *fmt, ...);
int fscanf(FILE *stream, const char *fmt, ...);

#endif