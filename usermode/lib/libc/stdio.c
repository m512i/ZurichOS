/* User-space stdio implementation for ZurichOS */

#include "stdio.h"
#include "syscall.h"
#include "string.h"

/* Low-level I/O helpers */
static void _write_fd(int fd, const char *buf, int len)
{
    _syscall3(SYS_WRITE, fd, (int)buf, len);
}

static void _write_str(int fd, const char *str)
{
    _write_fd(fd, str, (int)strlen(str));
}

static void _write_char(int fd, char c)
{
    _write_fd(fd, &c, 1);
}

static void _write_int(int fd, int n)
{
    char buf[12];
    int i = 0, neg = 0;
    if (n < 0) { neg = 1; n = -n; }
    if (n == 0) { _write_char(fd, '0'); return; }
    while (n > 0) { buf[i++] = '0' + (n % 10); n /= 10; }
    if (neg) _write_char(fd, '-');
    while (i > 0) _write_char(fd, buf[--i]);
}

static void _write_uint(int fd, unsigned int n)
{
    char buf[12];
    int i = 0;
    if (n == 0) { _write_char(fd, '0'); return; }
    while (n > 0) { buf[i++] = '0' + (n % 10); n /= 10; }
    while (i > 0) _write_char(fd, buf[--i]);
}

static void _write_hex(int fd, unsigned int n, int uppercase)
{
    const char *hex = uppercase ? "0123456789ABCDEF" : "0123456789abcdef";
    char buf[8];
    int i = 0;
    if (n == 0) { _write_char(fd, '0'); return; }
    while (n > 0) { buf[i++] = hex[n & 0xF]; n >>= 4; }
    while (i > 0) _write_char(fd, buf[--i]);
}

static int _buf_pos;
static char *_buf_ptr;

static void _buf_char(char c)
{
    if (_buf_ptr) _buf_ptr[_buf_pos] = c;
    _buf_pos++;
}

static void _buf_str(const char *s)
{
    while (*s) _buf_char(*s++);
}

static void _buf_int(int n)
{
    char buf[12];
    int i = 0, neg = 0;
    if (n < 0) { neg = 1; n = -n; }
    if (n == 0) { _buf_char('0'); return; }
    while (n > 0) { buf[i++] = '0' + (n % 10); n /= 10; }
    if (neg) _buf_char('-');
    while (i > 0) _buf_char(buf[--i]);
}

static void _buf_uint(unsigned int n)
{
    char buf[12];
    int i = 0;
    if (n == 0) { _buf_char('0'); return; }
    while (n > 0) { buf[i++] = '0' + (n % 10); n /= 10; }
    while (i > 0) _buf_char(buf[--i]);
}

static void _buf_hex(unsigned int n, int upper)
{
    const char *hex = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    char buf[8];
    int i = 0;
    if (n == 0) { _buf_char('0'); return; }
    while (n > 0) { buf[i++] = hex[n & 0xF]; n >>= 4; }
    while (i > 0) _buf_char(buf[--i]);
}

static void _vfprintf(int fd, const char *fmt, __builtin_va_list args)
{
    while (*fmt) {
        if (*fmt == '%') {
            fmt++;
            switch (*fmt) {
                case 'd': case 'i':
                    _write_int(fd, __builtin_va_arg(args, int)); break;
                case 'u':
                    _write_uint(fd, __builtin_va_arg(args, unsigned int)); break;
                case 'x':
                    _write_hex(fd, __builtin_va_arg(args, unsigned int), 0); break;
                case 'X':
                    _write_hex(fd, __builtin_va_arg(args, unsigned int), 1); break;
                case 'p':
                    _write_str(fd, "0x");
                    _write_hex(fd, __builtin_va_arg(args, unsigned int), 0); break;
                case 's': {
                    const char *s = __builtin_va_arg(args, const char *);
                    _write_str(fd, s ? s : "(null)");
                    break;
                }
                case 'c':
                    _write_char(fd, (char)__builtin_va_arg(args, int)); break;
                case '%':
                    _write_char(fd, '%'); break;
                default:
                    _write_char(fd, '%');
                    _write_char(fd, *fmt); break;
            }
        } else {
            _write_char(fd, *fmt);
        }
        fmt++;
    }
}

void printf(const char *fmt, ...)
{
    __builtin_va_list args;
    __builtin_va_start(args, fmt);
    _vfprintf(1, fmt, args);
    __builtin_va_end(args);
}

int fprintf(int fd, const char *fmt, ...)
{
    __builtin_va_list args;
    __builtin_va_start(args, fmt);
    _vfprintf(fd, fmt, args);
    __builtin_va_end(args);
    return 0;
}

int sprintf(char *buf, const char *fmt, ...)
{
    __builtin_va_list args;
    __builtin_va_start(args, fmt);

    _buf_ptr = buf;
    _buf_pos = 0;

    while (*fmt) {
        if (*fmt == '%') {
            fmt++;
            switch (*fmt) {
                case 'd': case 'i':
                    _buf_int(__builtin_va_arg(args, int)); break;
                case 'u':
                    _buf_uint(__builtin_va_arg(args, unsigned int)); break;
                case 'x':
                    _buf_hex(__builtin_va_arg(args, unsigned int), 0); break;
                case 'X':
                    _buf_hex(__builtin_va_arg(args, unsigned int), 1); break;
                case 'p':
                    _buf_str("0x");
                    _buf_hex(__builtin_va_arg(args, unsigned int), 0); break;
                case 's': {
                    const char *s = __builtin_va_arg(args, const char *);
                    _buf_str(s ? s : "(null)");
                    break;
                }
                case 'c':
                    _buf_char((char)__builtin_va_arg(args, int)); break;
                case '%':
                    _buf_char('%'); break;
                default:
                    _buf_char('%');
                    _buf_char(*fmt); break;
            }
        } else {
            _buf_char(*fmt);
        }
        fmt++;
    }

    _buf_char('\0');
    __builtin_va_end(args);
    return _buf_pos - 1;
}

int puts(const char *str)
{
    _write_str(1, str);
    _write_char(1, '\n');
    return 0;
}

int putchar(int c)
{
    _write_char(1, (char)c);
    return c;
}

int fputs(const char *str, int fd)
{
    _write_str(fd, str);
    return 0;
}

int getchar(void)
{
    char c;
    int n = _syscall3(SYS_READ, 0, (int)&c, 1);
    if (n <= 0) return EOF;
    return (int)(unsigned char)c;
}

char *gets(char *buf, int size)
{
    int pos = 0;
    while (pos < size - 1) {
        int c = getchar();
        if (c == EOF) break;
        if (c == '\n' || c == '\r') {
            break;
        }
        buf[pos++] = (char)c;
    }
    buf[pos] = '\0';
    return pos > 0 ? buf : NULL;
}
