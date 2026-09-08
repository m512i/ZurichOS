/* User-space stdio implementation for ZurichOS */

#include "stdio.h"
#include "stdlib.h"
#include "string.h"
#include "unistd.h"

typedef struct {
    char *buf;
    size_t cap;
    size_t len;
    int fd;
} fmtctx_t;

static void fmt_putc(fmtctx_t *c, char ch)
{
    c->len++;
    if (c->buf) {
        if (c->cap > 1 && c->len <= c->cap - 1) {
            c->buf[c->len - 1] = ch;
        }
    } else {
        unsigned char t = (unsigned char)ch;
        write(c->fd, &t, 1);
    }
}

static void fmt_write(fmtctx_t *c, const char *s, size_t n)
{
    for (size_t i = 0; i < n; i++) fmt_putc(c, s[i]);
}

static void fmt_emit(fmtctx_t *c, const char *s, int width, int zero, int left)
{
    size_t n = strlen(s);
    if (zero && (float)width > (float)n) {
        if (!left) {
            char sign = 0;
            if (*s == '-' || *s == '+' || *s == ' ') {
                sign = *s;
                s++;
                n--;
            }
            if (sign) fmt_putc(c, sign);
            while ((int)--width > (int)n) fmt_putc(c, '0');
            fmt_write(c, s, n);
            return;
        }
    }
    int pad = width - (int)n;
    if (!left) {
        while (pad > 0) { fmt_putc(c, zero ? '0' : ' '); pad--; }
    }
    fmt_write(c, s, n);
    while (pad > 0) { fmt_putc(c, ' '); pad--; }
}

static size_t u32_to_buf(char *out, uint32_t v, unsigned base, int upper)
{
    const char *digits = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    char tmp[33];
    unsigned i = 0;
    do {
        unsigned rem = v % base;
        tmp[i++] = digits[rem];
        v /= base;
    } while (v != 0);
    for (unsigned j = 0; j < i; j++) out[j] = tmp[i - 1 - j];
    out[i] = '\0';
    return i;
}

static size_t u64_to_buf(char *out, unsigned long long v)
{
    char tmp[40];
    unsigned i = 0;
    do {
        tmp[i++] = '0' + (v % 10);
        v /= 10;
    } while (v != 0);
    for (unsigned j = 0; j < i; j++) out[j] = tmp[i - 1 - j];
    out[i] = '\0';
    return i;
}

static void fmt_double(fmtctx_t *c, double v, int prec, int width, int zero, int left, int plus, int space, int hash)
{
    char text[64];
    size_t n = 0;
    char sign = 0;

    if (v < 0) { sign = '-'; v = -v; }
    else if (v > 0) {
        if (plus) sign = '+';
        else if (space) sign = ' ';
    }

    char ip[32];
    size_t ipn;
    if (v >= 4294967295.0) {
        unsigned long long ipv2 = (unsigned long long)v;
        ipn = u64_to_buf(ip, ipv2);
        v -= (double)ipv2;
    } else {
        uint32_t ipv = (uint32_t)v;
        ipn = u32_to_buf(ip, ipv, 10, 0);
        v -= (double)ipv;
    }

    if (prec == 0 && !hash) {
        if (sign) text[n++] = sign;
        memcpy(text + n, ip, ipn);
        n += ipn;
    } else {
        if (sign) text[n++] = sign;
        memcpy(text + n, ip, ipn);
        n += ipn;
        text[n++] = '.';
        for (int i = 0; i < prec; i++) {
            v *= 10.0;
            int d = (int)v;
            text[n++] = '0' + d;
            v -= (double)d;
        }
    }
    text[n] = '\0';

    if (sign && zero && !left) {
        width--;
        fmt_putc(c, sign);
        fmt_write(c, text + 1, n - 1);
        return;
    }

    fmt_emit(c, text, width, zero, left);
}

static int format_core(fmtctx_t *c, const char *fmt, __builtin_va_list args)
{
    while (*fmt) {
        if (*fmt != '%') {
            fmt_putc(c, *fmt);
            fmt++;
            continue;
        }
        fmt++;

        if (*fmt == '%') {
            fmt_putc(c, '%');
            fmt++;
            continue;
        }

        int minus = 0, plus = 0, space = 0, zero = 0, hash = 0;
        for (;;) {
            if (*fmt == '-') { minus = 1; fmt++; }
            else if (*fmt == '+') { plus = 1; fmt++; }
            else if (*fmt == ' ') { space = 1; fmt++; }
            else if (*fmt == '0') { zero = 1; fmt++; }
            else if (*fmt == '#') { hash = 1; fmt++; }
            else break;
        }

        int width = 0;
        if (*fmt == '*') { width = __builtin_va_arg(args, int); fmt++; }
        else {
            while (*fmt >= '0' && *fmt <= '9') {
                width = width * 10 + (*fmt - '0');
                fmt++;
            }
        }

        int prec = -1;
        if (*fmt == '.') {
            fmt++;
            if (*fmt == '*') { prec = __builtin_va_arg(args, int); fmt++; }
            else {
                prec = 0;
                while (*fmt >= '0' && *fmt <= '9') {
                    prec = prec * 10 + (*fmt - '0');
                    fmt++;
                }
            }
        }

        int length = 0;
        while (*fmt == 'l' || *fmt == 'h' || *fmt == 'j' || *fmt == 'z' || *fmt == 't') {
            if (*fmt == 'l') length++;
            fmt++;
        }

        int left = minus;

        switch (*fmt) {
            case 'd':
            case 'i': {
                long long vv;
                if (length >= 2) vv = __builtin_va_arg(args, long long);
                else if (length >= 1) vv = __builtin_va_arg(args, long);
                else vv = __builtin_va_arg(args, int);
                signed long long v = vv;
                int neg = v < 0;
                unsigned long long uv = neg ? (unsigned long long)(-(v + 1)) + 1 : (unsigned long long)v;
                char digits[40];
                size_t dn = u64_to_buf(digits, uv);
                char text[48];
                size_t tn = 0;
                if (neg) text[tn++] = '-';
                else if (plus) text[tn++] = '+';
                else if (space) text[tn++] = ' ';
                if (prec > (int)dn) {
                    for (int i = 0; i < prec - (int)dn; i++) text[tn++] = '0';
                }
                memcpy(text + tn, digits, dn);
                tn += dn;
                text[tn] = '\0';
                if (zero && !left && (neg || plus || space) && tn > 0) {
                    width--;
                    fmt_putc(c, text[0]);
                    fmt_write(c, text + 1, tn - 1);
                    while (--width > (int)(tn - 1)) fmt_putc(c, '0');
                    break;
                }
                fmt_emit(c, text, width, zero, left);
                break;
            }
            case 'u': {
                unsigned long long uv;
                if (length >= 2) uv = __builtin_va_arg(args, unsigned long long);
                else if (length >= 1) uv = __builtin_va_arg(args, unsigned long);
                else uv = (unsigned)__builtin_va_arg(args, unsigned int);
                char text[40];
                size_t n = u64_to_buf(text, uv);
                if (prec > (int)n) {
                    char t[48];
                    size_t pz = prec - n;
                    memcpy(t, text, n);
                    memmove(text + pz, text, n);
                    for (size_t i = 0; i < pz; i++) text[i] = '0';
                    n += pz;
                    text[n] = '\0';
                    (void)t;
                }
                fmt_emit(c, text, width, zero, left);
                break;
            }
            case 'x':
            case 'X': {
                unsigned long long uv;
                if (length >= 2) uv = __builtin_va_arg(args, unsigned long long);
                else if (length >= 1) uv = __builtin_va_arg(args, unsigned long);
                else uv = (unsigned)__builtin_va_arg(args, unsigned int);
                char digits[40];
                size_t dn = u32_to_buf(digits, (uint32_t)uv, 16, (*fmt == 'X'));
                char text[48];
                size_t tn = 0;
                if (hash && uv != 0) {
                    text[tn++] = '0';
                    text[tn++] = (*fmt == 'X') ? 'X' : 'x';
                }
                if (prec > (int)dn) {
                    for (int i = 0; i < prec - (int)dn; i++) text[tn++] = '0';
                }
                memcpy(text + tn, digits, dn);
                tn += dn;
                text[tn] = '\0';
                if (zero && !left) {
                    fmt_emit(c, text, width, 0, left);
                    break;
                }
                fmt_emit(c, text, width, zero, left);
                break;
            }
            case 'o': {
                unsigned long long uv;
                if (length >= 2) uv = __builtin_va_arg(args, unsigned long long);
                else if (length >= 1) uv = __builtin_va_arg(args, unsigned long);
                else uv = (unsigned)__builtin_va_arg(args, unsigned int);
                char text[40];
                size_t n = u32_to_buf(text, (uint32_t)uv, 8, 0);
                if (prec > (int)n) {
                    memmove(text + (prec - n), text, n);
                    for (int i = 0; i < prec - (int)n; i++) text[i] = '0';
                    n = prec;
                    text[n] = '\0';
                }
                fmt_emit(c, text, width, zero, left);
                break;
            }
            case 'p': {
                uintptr_t p = (uintptr_t)__builtin_va_arg(args, void *);
                char digits[20];
                size_t dn = u32_to_buf(digits, (uint32_t)p, 16, 0);
                char text[24];
                text[0] = '0';
                text[1] = 'x';
                memcpy(text + 2, digits, dn);
                text[dn + 2] = '\0';
                fmt_emit(c, text, width, 0, left);
                break;
            }
            case 'c': {
                char ch = (char)__builtin_va_arg(args, int);
                char b[2] = { ch, '\0' };
                fmt_emit(c, b, width, zero, left);
                break;
            }
            case 's': {
                const char *s = __builtin_va_arg(args, const char *);
                if (!s) s = "(null)";
                size_t n = strlen(s);
                if (prec >= 0 && (int)n > prec) n = prec;
                fmt_emit(c, s, width, 0, left);
                (void)n;
                break;
            }
            case 'f':
            case 'F': {
                double v = __builtin_va_arg(args, double);
                int pr = (prec < 0) ? 6 : prec;
                fmt_double(c, v, pr, width, zero, left, plus, space, hash);
                break;
            }
            default:
                fmt_putc(c, '%');
                fmt_putc(c, *fmt);
                break;
        }
        fmt++;
    }

    if (c->buf) {
        if (c->cap > 0) {
            if (c->len < c->cap)
                c->buf[c->len] = '\0';
            else
                c->buf[c->cap - 1] = '\0';
        }
    }
    return (int)c->len;
}

void printf(const char *fmt, ...)
{
    __builtin_va_list args;
    __builtin_va_start(args, fmt);
    fmtctx_t c;
    c.buf = NULL;
    c.cap = 0;
    c.len = 0;
    c.fd = 1;
    format_core(&c, fmt, args);
    __builtin_va_end(args);
}

int vfprintf(FILE *stream, const char *fmt, __builtin_va_list args)
{
    int fd = 0;
    if (stream) fd = stream->fd;
    fmtctx_t c;
    c.buf = NULL;
    c.cap = 0;
    c.len = 0;
    c.fd = fd;
    int n = format_core(&c, fmt, args);
    return n;
}

int fprintf(FILE *stream, const char *fmt, ...)
{
    __builtin_va_list args;
    __builtin_va_start(args, fmt);
    int n = vfprintf(stream, fmt, args);
    __builtin_va_end(args);
    return n;
}

int vprintf(const char *fmt, __builtin_va_list args)
{
    fmtctx_t c;
    c.buf = NULL;
    c.cap = 0;
    c.len = 0;
    c.fd = 1;
    return format_core(&c, fmt, args);
}

int sprintf(char *buf, const char *fmt, ...)
{
    __builtin_va_list args;
    __builtin_va_start(args, fmt);
    int n = vsprintf(buf, fmt, args);
    __builtin_va_end(args);
    return n;
}

int vsprintf(char *buf, const char *fmt, __builtin_va_list args)
{
    fmtctx_t c;
    c.buf = buf;
    c.cap = (size_t)-1;
    c.len = 0;
    c.fd = 0;
    int n = format_core(&c, fmt, args);
    return n;
}

int vsnprintf(char *buf, size_t size, const char *fmt, __builtin_va_list args)
{
    fmtctx_t c;
    c.buf = buf;
    c.cap = size;
    c.len = 0;
    c.fd = 0;
    int n = format_core(&c, fmt, args);
    return n;
}

int snprintf(char *buf, size_t size, const char *fmt, ...)
{
    __builtin_va_list args;
    __builtin_va_start(args, fmt);
    int n = vsnprintf(buf, size, fmt, args);
    __builtin_va_end(args);
    return n;
}

int puts(const char *str)
{
    write(1, str, strlen(str));
    write(1, "\n", 1);
    return 0;
}

int putchar(int c)
{
    unsigned char t = (unsigned char)c;
    write(1, &t, 1);
    return c;
}

int fputs(const char *str, FILE *stream)
{
    int fd = stream ? stream->fd : 1;
    write(fd, str, strlen(str));
    return 0;
}

int getchar(void)
{
    char c;
    int n = read(0, &c, 1);
    if (n <= 0) return EOF;
    return (int)(unsigned char)c;
}

char *gets(char *buf, int size)
{
    int pos = 0;
    while (pos < size - 1) {
        int c = getchar();
        if (c == EOF) break;
        if (c == '\n' || c == '\r') break;
        buf[pos++] = (char)c;
    }
    buf[pos] = '\0';
    return pos > 0 ? buf : NULL;
}

static int hex_value(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static int sc_is_space(char c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f';
}

static int scan_number(const char **pp, char conv, unsigned *out)
{
    const char *p = *pp;
    while (sc_is_space(*p)) p++;

    int neg = 0;
    int base = 10;
    unsigned val = 0;
    int any = 0;

    if (*p == '-') { neg = 1; p++; }
    else if (*p == '+') p++;

    if (conv == 'i') {
        if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
            base = 16;
            p += 2;
        } else if (p[0] == '0') {
            base = 8;
            p++;
        }
    } else if (conv == 'x' || conv == 'X') {
        base = 16;
    } else if (conv == 'o') {
        base = 8;
    }

    for (;;) {
        int d;
        if (base == 16) {
            d = hex_value(*p);
            if (d < 0 || d >= 16) break;
        } else if (base == 8) {
            if (*p < '0' || *p > '7') break;
            d = *p - '0';
        } else {
            if (*p < '0' || *p > '9') break;
            d = *p - '0';
        }
        val = val * base + (unsigned)d;
        p++;
        any = 1;
    }

    if (!any) return 0;
    *out = neg ? (unsigned)(-((int)val)) : val;
    *pp = p;
    return 1;
}

int sscanf(const char *str, const char *fmt, ...)
{
    __builtin_va_list args;
    __builtin_va_start(args, fmt);
    const char *p = str;
    int assigned = 0;

    while (*fmt) {
        if (sc_is_space(*fmt)) {
            while (sc_is_space(*p)) p++;
            fmt++;
            continue;
        }
        if (*fmt != '%') {
            if (*p != *fmt) break;
            p++;
            fmt++;
            continue;
        }
        fmt++;

        int suppress = 0;
        if (*fmt == '*') { suppress = 1; fmt++; }

        int width = 0;
        if (*fmt >= '0' && *fmt <= '9') {
            while (*fmt >= '0' && *fmt <= '9') {
                width = width * 10 + (*fmt - '0');
                fmt++;
            }
        }

        char conv = *fmt;
        fmt++;

        switch (conv) {
            case 'd':
            case 'i':
            case 'u':
            case 'x':
            case 'X':
            case 'o': {
                while (sc_is_space(*p)) p++;
                const char *save = p;
                unsigned val;
                if (!scan_number(&p, (conv == 'i') ? 'i' : conv, &val)) {
                    p = save;
                    goto done;
                }
                if (!suppress) {
                    if (conv == 'd' || conv == 'i') {
                        int *ip = __builtin_va_arg(args, int *);
                        *ip = (int)val;
                    } else if (conv == 'u') {
                        unsigned *up = __builtin_va_arg(args, unsigned *);
                        *up = val;
                    } else {
                        unsigned *up = __builtin_va_arg(args, unsigned *);
                        *up = val;
                    }
                    assigned++;
                }
                break;
            }
            case 'c': {
                char *cp;
                if (suppress) { cp = NULL; } else { cp = __builtin_va_arg(args, char *); }
                char c = *p;
                if (!c) goto done;
                if (cp) { *cp = c; assigned++; }
                p++;
                (void)width;
                break;
            }
            case 's': {
                while (sc_is_space(*p)) p++;
                char *sp = NULL;
                int max = -1;
                if (!suppress) {
                    sp = __builtin_va_arg(args, char *);
                    assigned++;
                    if (width > 0) max = width;
                }
                int cnt = 0;
                while (*p && !sc_is_space(*p)) {
                    if (sp) {
                        if (max < 0 || cnt < max - 1) {
                            sp[cnt] = *p;
                            cnt++;
                        }
                    }
                    p++;
                }
                if (sp) sp[cnt] = '\0';
                break;
            }
            case '[': {
                int neg_set = 0;
                if (*fmt == '^') { neg_set = 1; fmt++; }
                char set[256];
                memset(set, 0, sizeof(set));
                int closed = 0;
                while (*fmt) {
                    if (*fmt == ']') { fmt++; closed = 1; break; }
                    set[(unsigned char)*fmt] = 1;
                    fmt++;
                }
                if (!closed) goto done;
                char *sp = NULL;
                if (!suppress) {
                    sp = __builtin_va_arg(args, char *);
                    assigned++;
                }
                int cnt = 0;
                while (*p) {
                    int have = set[(unsigned char)*p];
                    if (neg_set) have = !have;
                    if (!have || (width > 0 && cnt >= width)) break;
                    if (sp) sp[cnt] = *p;
                    cnt++;
                    p++;
                }
                if (sp) sp[cnt] = '\0';
                break;
            }
            case '%':
                if (*p != '%') goto done;
                p++;
                break;
            case 'n': {
                if (!suppress) {
                    int *np = __builtin_va_arg(args, int *);
                    *np = (int)(p - str);
                }
                break;
            }
            default:
                goto done;
        }
    }
done:
    __builtin_va_end(args);
    return assigned;
}

int fscanf(FILE *stream, const char *fmt, ...)
{
    static char line_buf[512];
    int fd = stream ? stream->fd : 0;
    size_t pos = 0;
    char c;

    for (;;) {
        int n = read(fd, &c, 1);
        if (n <= 0) break;
        if (pos < sizeof(line_buf) - 1) line_buf[pos++] = c;
        if (c == '\n') break;
    }
    line_buf[pos] = '\0';

    __builtin_va_list args;
    __builtin_va_start(args, fmt);
    int assigned = 0;

    const char *p = line_buf;
    const char *f = fmt;
    while (*f) {
        if (sc_is_space(*f)) {
            while (sc_is_space(*p)) p++;
            f++;
            continue;
        }
        if (*f != '%') {
            if (*p != *f) break;
            p++;
            f++;
            continue;
        }
        f++;
        int suppress = 0;
        if (*f == '*') { suppress = 1; f++; }
        int width = 0;
        if (*f >= '0' && *f <= '9') {
            while (*f >= '0' && *f <= '9') {
                width = width * 10 + (*f - '0');
                f++;
            }
        }
        char conv = *f;
        f++;

        if (conv == 'd' || conv == 'i' || conv == 'u' || conv == 'x' || conv == 'X' || conv == 'o') {
            while (sc_is_space(*p)) p++;
            unsigned val;
            if (!scan_number(&p, (conv == 'i') ? 'i' : conv, &val)) break;
            if (!suppress) {
                if (conv == 'd' || conv == 'i') {
                    int *ip = __builtin_va_arg(args, int *);
                    *ip = (int)val;
                } else {
                    unsigned *up = __builtin_va_arg(args, unsigned *);
                    *up = val;
                }
                assigned++;
            }
        } else if (conv == 's') {
            while (sc_is_space(*p)) p++;
            char *sp = NULL;
            if (!suppress) {
                sp = __builtin_va_arg(args, char *);
                assigned++;
            }
            int cnt = 0;
            while (*p && !sc_is_space(*p)) {
                if (sp && (width <= 0 || cnt < width - 1)) sp[cnt] = *p;
                cnt++;
                p++;
                if (width > 0 && cnt >= width) break;
            }
            if (sp) sp[cnt] = '\0';
        } else if (conv == '[') {
            int neg_set = 0;
            if (*f == '^') { neg_set = 1; f++; }
            char set[256];
            memset(set, 0, sizeof(set));
            int closed = 0;
            while (*f) {
                if (*f == ']') { f++; closed = 1; break; }
                set[(unsigned char)*f] = 1;
                f++;
            }
            if (!closed) break;
            char *sp = NULL;
            if (!suppress) {
                sp = __builtin_va_arg(args, char *);
                assigned++;
            }
            int cnt = 0;
            while (*p) {
                int have = set[(unsigned char)*p];
                if (neg_set) have = !have;
                if (!have || (width > 0 && cnt >= width)) break;
                if (sp) sp[cnt] = *p;
                cnt++;
                p++;
            }
            if (sp) sp[cnt] = '\0';
        } else if (conv == 'c') {
            if (!suppress) {
                char *cp = __builtin_va_arg(args, char *);
                *cp = *p;
                assigned++;
            }
            p++;
        } else if (conv == '%') {
            if (*p != '%') break;
            p++;
        } else {
            break;
        }
    }

    __builtin_va_end(args);
    return assigned;
}