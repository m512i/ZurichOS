/* head - output the first lines of a file */

#include "../lib/libc/stdio.h"
#include "../lib/libc/unistd.h"
#include "../lib/libc/stdlib.h"

int main(int argc, char **argv)
{
    if (argc < 2) {
        printf("Usage: head [-n N] <file>\n");
        return 1;
    }

    int nlines = 10;
    const char *file = NULL;

    for (int i = 1; i < argc; i++) {
        if (argv[i][0] == '-' && argv[i][1] == 'n' && i + 1 < argc) {
            nlines = atoi(argv[++i]);
        } else {
            file = argv[i];
        }
    }

    if (!file) {
        printf("head: missing file\n");
        return 1;
    }

    int fd = open(file, 0);
    if (fd < 0) {
        printf("head: %s: No such file\n", file);
        return 1;
    }

    int lines = 0;
    char buf[1];
    while (lines < nlines) {
        int n = read(fd, buf, 1);
        if (n <= 0) break;
        putchar(buf[0]);
        if (buf[0] == '\n') lines++;
    }
    close(fd);
    return 0;
}
