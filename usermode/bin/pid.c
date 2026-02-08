/* pid - print process ID */

#include "../lib/libc/stdio.h"
#include "../lib/libc/unistd.h"

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    printf("PID: %d\n", getpid());
    printf("PPID: %d\n", getppid());
    return 0;
}
