/* stat - display file status */

#include "../lib/libc/stdio.h"
#include "../lib/libc/unistd.h"
#include "../lib/libc/syscall.h"

int main(int argc, char **argv)
{
    if (argc < 2) {
        printf("Usage: stat <file>...\n");
        return 1;
    }

    for (int i = 1; i < argc; i++) {
        unsigned int info[8];
        int ret = _syscall2(SYS_STAT, (int)argv[i], (int)info);
        if (ret < 0) {
            printf("stat: cannot stat '%s': No such file\n", argv[i]);
            continue;
        }

        printf("  File: %s\n", argv[i]);
        printf("  Inode: %u\n", info[0]);
        printf("  Type: %s\n", (info[1] & 0x02) ? "directory" : "file");
        printf("  Size: %u\n", info[2]);
        printf("  Uid: %u  Gid: %u\n", info[3], info[4]);
        printf("  Perms: %u\n", info[5]);
    }
    return 0;
}
