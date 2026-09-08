/* FILE-based buffered I/O for ZurichOS (minimal libc) */

#include "stdio.h"
#include "stdlib.h"
#include "string.h"
#include "unistd.h"

#define O_RDONLY_ZOS 0x0001
#define O_WRONLY_MASK 0x0002
#define O_RDWR_ZOS   0x0003
#define O_APPEND_ZOS 0x0008
#define O_CREAT_ZOS  0x0100
#define O_TRUNC_ZOS  0x0200

FILE stdin_file  = { 0, 0, 0, 0 };
FILE stdout_file = { 1, 0, 0, 0 };
FILE stderr_file = { 2, 0, 0, 0 };

FILE *fopen(const char *path, const char *mode)
{
    if (!path || !mode) return NULL;

    int flags = 0;
    const char *m = mode;
    int plus = 0;

    /* consume leading "r"/"w"/"a" */
    if (*m == 'r') flags = O_RDONLY_ZOS;
    else if (*m == 'w') flags = O_WRONLY_MASK | O_CREAT_ZOS | O_TRUNC_ZOS;
    else if (*m == 'a') flags = O_WRONLY_MASK | O_CREAT_ZOS | O_APPEND_ZOS;
    else return NULL;
    m++;

    if (*m == 'b') m++; /* ignore binary flag */
    if (*m == '+') { plus = 1; m++; }

    if (plus) {
        if (flags == O_RDONLY_ZOS)
            flags = O_RDWR_ZOS;
        else
            flags = (flags & ~O_WRONLY_MASK) | O_RDWR_ZOS;
    }

    int fd = open(path, flags);
    if (fd < 0) return NULL;

    FILE *f = (FILE *)malloc(sizeof(FILE));
    if (!f) {
        close(fd);
        return NULL;
    }
    memset(f, 0, sizeof(*f));
    f->fd = fd;
    return f;
}

int fclose(FILE *stream)
{
    if (!stream) return EOF;
    int r = 0;
    if (stream->flags & 1) r = -1;
    int c = close(stream->fd);
    free(stream);
    return (c < 0 || r < 0) ? EOF : 0;
}

size_t fread(void *ptr, size_t size, size_t nmemb, FILE *stream)
{
    if (!stream || !ptr) return 0;
    size_t total = size * nmemb;
    if (total == 0) return 0;

    size_t got = 0;
    while (got < total) {
        ssize_t n = read(stream->fd, (char *)ptr + got, total - got);
        if (n <= 0) {
            if (n == 0) stream->eof = 1;
            else stream->error = 1;
            break;
        }
        got += (size_t)n;
    }
    return (size / size) ? got / size : 0;
}

size_t fwrite(const void *ptr, size_t size, size_t nmemb, FILE *stream)
{
    if (!stream || !ptr) return 0;
    size_t total = size * nmemb;
    if (total == 0) return 0;

    size_t wrote = 0;
    while (wrote < total) {
        ssize_t n = write(stream->fd, (const char *)ptr + wrote, total - wrote);
        if (n <= 0) {
            stream->error = 1;
            break;
        }
        wrote += (size_t)n;
    }
    return wrote / size;
}

int fseek(FILE *stream, long offset, int whence)
{
    if (!stream) return -1;
    off_t r = lseek(stream->fd, (off_t)offset, whence);
    if (r < 0) return -1;
    stream->eof = 0;
    return 0;
}

long ftell(FILE *stream)
{
    if (!stream) return -1;
    return (long)lseek(stream->fd, 0, 1);
}

int fflush(FILE *stream)
{
    if (!stream) return EOF;
    /* unbuffered in this minimal libc; nothing to flush */
    return 0;
}

int fputc(int c, FILE *stream)
{
    unsigned char ch = (unsigned char)c;
    int fd = stream ? stream->fd : 1;
    ssize_t n = write(fd, &ch, 1);
    if (n != 1) return EOF;
    return c;
}

int fgetc(FILE *stream)
{
    if (!stream) return EOF;
    if (stream->eof) return EOF;
    unsigned char ch;
    ssize_t n = read(stream->fd, &ch, 1);
    if (n == 0) { stream->eof = 1; return EOF; }
    if (n < 0) { stream->error = 1; return EOF; }
    return (int)ch;
}

int remove(const char *path)
{
    return unlink(path) == 0 ? 0 : -1;
}

int rename(const char *oldpath, const char *newpath)
{
    if (!oldpath || !newpath) return -1;

    FILE *a = fopen(oldpath, "rb");
    if (!a) return -1;
    FILE *b = fopen(newpath, "wb");
    if (!b) { fclose(a); return -1; }

    char chunk[1024];
    size_t r;
    int ok = 1;
    while ((r = fread(chunk, 1, sizeof(chunk), a)) > 0) {
        if (fwrite(chunk, 1, r, b) != r) { ok = 0; break; }
    }
    fclose(a);
    fclose(b);
    if (!ok) return -1;

    unlink(oldpath);
    return 0;
}