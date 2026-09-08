/* ls - list directory contents */

#include "../lib/libc/stdio.h"
#include "../lib/libc/unistd.h"
#include "../lib/libc/string.h"
#include "../lib/libc/syscall.h"

#define DT_DIR 4
#define DT_REG 8

int main(int argc, char **argv)
{
    const char *path;
    char cwd[256];

    if (argc >= 2) {
        path = argv[1];
    } else {
        if (getcwd(cwd, sizeof(cwd))) {
            path = cwd;
        } else {
            path = "/";
        }
    }

    char buf[4096];
    int bytes = getdents(path, buf, sizeof(buf));
    if (bytes < 0) {
        printf("ls: cannot access '%s': No such file or directory\n", path);
        return 1;
    }
    if (bytes == 0) {
        return 0;
    }

    int pos = 0;
    while (pos < bytes) {
        unsigned short reclen = *(unsigned short *)(buf + pos + 4);
        unsigned char type = (unsigned char)buf[pos + 6];
        const char *name = buf + pos + 7;

        if (type == DT_DIR) {
            printf("%s/\n", name);
        } else {
            printf("%s\n", name);
        }

        pos += reclen;
        if (reclen == 0) break;
    }

    return 0;
}
