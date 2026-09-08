#include "stdlib.h"
#include "unistd.h"
#include "string.h"
#include "stdio.h"

void exit(int status)
{
    _exit(status);
}


typedef struct block_header {
    uint32_t size;
    uint32_t magic;
    struct block_header *next;
    int free;
} block_header_t;

#define BLOCK_MAGIC 0xDEADBEEF
#define ALIGN(x) (((x) + 7) & ~7)

static block_header_t *heap_head = NULL;

static block_header_t *find_free_block(uint32_t size)
{
    block_header_t *curr = heap_head;
    while (curr) {
        if (curr->free && curr->size >= size) {
            return curr;
        }
        curr = curr->next;
    }
    return NULL;
}

void *malloc(size_t size)
{
    if (size == 0) return NULL;

    size = ALIGN(size);

    
    block_header_t *block = find_free_block(size);
    if (block) {
        block->free = 0;
        return (void *)(block + 1);
    }

    
    uint32_t total = sizeof(block_header_t) + size;
    block = (block_header_t *)sbrk((int)total);
    if (block == (void *)-1) return NULL;

    block->size = size;
    block->magic = BLOCK_MAGIC;
    block->next = heap_head;
    block->free = 0;
    heap_head = block;

    return (void *)(block + 1);
}

void free(void *ptr)
{
    if (!ptr) return;

    block_header_t *block = (block_header_t *)ptr - 1;
    if (block->magic != BLOCK_MAGIC) return;

    block->free = 1;
}

void *calloc(size_t nmemb, size_t size)
{
    size_t total = nmemb * size;
    void *ptr = malloc(total);
    if (ptr) {
        memset(ptr, 0, total);
    }
    return ptr;
}

void *realloc(void *ptr, size_t size)
{
    if (!ptr) return malloc(size);
    if (size == 0) { free(ptr); return NULL; }

    block_header_t *block = (block_header_t *)ptr - 1;
    if (block->magic != BLOCK_MAGIC) return NULL;

    if (block->size >= size) return ptr;

    void *new_ptr = malloc(size);
    if (!new_ptr) return NULL;

    memcpy(new_ptr, ptr, block->size);
    free(ptr);
    return new_ptr;
}

int atoi(const char *str)
{
    int result = 0;
    int sign = 1;

    while (*str == ' ' || *str == '\t') str++;

    if (*str == '-') { sign = -1; str++; }
    else if (*str == '+') { str++; }

    while (*str >= '0' && *str <= '9') {
        result = result * 10 + (*str - '0');
        str++;
    }

    return sign * result;
}

long atol(const char *str)
{
    return (long)atoi(str);
}

int abs(int n)
{
    return n < 0 ? -n : n;
}

long labs(long n)
{
    return n < 0 ? -n : n;
}

double atof(const char *str)
{
    double result = 0.0;
    double factor = 1.0;
    int exp = 0;

    while (*str == ' ' || *str == '\t') str++;

    int neg = 0;
    if (*str == '-') { neg = 1; str++; }
    else if (*str == '+') str++;

    while (*str >= '0' && *str <= '9') {
        result = result * 10.0 + (*str - '0');
        str++;
    }

    if (*str == '.') {
        str++;
        while (*str >= '0' && *str <= '9') {
            result = result * 10.0 + (*str - '0');
            factor *= 10.0;
            str++;
        }
    }

    if (*str == 'e' || *str == 'E') {
        str++;
        int eneg = 0;
        if (*str == '-') { eneg = 1; str++; }
        else if (*str == '+') str++;
        while (*str >= '0' && *str <= '9') {
            exp = exp * 10 + (*str - '0');
            str++;
        }
        if (eneg) exp = -exp;
    }

    result /= factor;

    while (exp > 0) { result *= 10.0; exp--; }
    while (exp < 0) { result /= 10.0; exp++; }

    return neg ? -result : result;
}

char *getenv(const char *name)
{
    (void)name;
    return NULL;
}

int errno = 0;

int system(const char *command)
{
    (void)command;
    return -1;
}

void __assert_fail(const char *expr, const char *file, int line)
{
    printf("Assertion failed: %s (%s:%d)\n", expr, file, line);
    _exit(1);
}

char *itoa(int value, char *str, int base)
{
    char *p = str;
    char *p1, *p2;
    int neg = 0;
    unsigned int uvalue;

    if (base < 2 || base > 36) {
        *str = '\0';
        return str;
    }

    if (value < 0 && base == 10) {
        neg = 1;
        uvalue = (unsigned int)(-(value + 1)) + 1;
    } else {
        uvalue = (unsigned int)value;
    }

    do {
        unsigned int rem = uvalue % (unsigned int)base;
        *p++ = (rem < 10) ? ('0' + rem) : ('a' + rem - 10);
        uvalue /= (unsigned int)base;
    } while (uvalue);

    if (neg) *p++ = '-';
    *p = '\0';

    
    p1 = str;
    p2 = p - 1;
    while (p1 < p2) {
        char tmp = *p1;
        *p1 = *p2;
        *p2 = tmp;
        p1++;
        p2--;
    }

    return str;
}
