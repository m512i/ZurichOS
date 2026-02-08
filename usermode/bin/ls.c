/* ls - list directory contents */

#include "../lib/libc/stdio.h"
#include "../lib/libc/unistd.h"
#include "../lib/libc/syscall.h"

/* Minimal directory listing - reads directory via open+read */
int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    printf("ls: directory listing requires readdir syscall (not yet implemented)\n");
    printf("Use the kernel shell 'ls' command for now.\n");
    return 0;
}
