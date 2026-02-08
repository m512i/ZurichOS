/* wc - word, line, character count */

#include "../lib/libc/stdio.h"
#include "../lib/libc/unistd.h"

int main(int argc, char **argv)
{
    if (argc < 2) {
        printf("Usage: wc <file>\n");
        return 1;
    }

    int fd = open(argv[1], 0);
    if (fd < 0) {
        printf("wc: %s: No such file\n", argv[1]);
        return 1;
    }

    int lines = 0, words = 0, chars = 0;
    int in_word = 0;
    char buf[1];

    while (read(fd, buf, 1) > 0) {
        chars++;
        if (buf[0] == '\n') lines++;
        if (buf[0] == ' ' || buf[0] == '\t' || buf[0] == '\n') {
            in_word = 0;
        } else if (!in_word) {
            in_word = 1;
            words++;
        }
    }
    close(fd);

    printf("  %d  %d  %d %s\n", lines, words, chars, argv[1]);
    return 0;
}
