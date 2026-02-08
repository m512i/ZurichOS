/* echo - print arguments to stdout */

#include "../lib/libc/stdio.h"

int main(int argc, char **argv)
{
    for (int i = 1; i < argc; i++) {
        if (i > 1) putchar(' ');
        printf("%s", argv[i]);
    }
    /* If no args from kernel, just print a newline */
    putchar('\n');
    return 0;
}
