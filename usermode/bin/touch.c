/* touch - create empty file */

#include "../lib/libc/stdio.h"
#include "../lib/libc/unistd.h"

#define O_CREAT 0x40

int main(int argc, char **argv)
{
    if (argc < 2) {
        printf("Usage: touch <file>...\n");
        return 1;
    }

    int ret = 0;
    for (int i = 1; i < argc; i++) {
        int fd = open(argv[i], O_CREAT);
        if (fd < 0) {
            printf("touch: cannot create '%s'\n", argv[i]);
            ret = 1;
        } else {
            close(fd);
        }
    }
    return ret;
}
