/* uname - print system information */

#include "../lib/libc/stdio.h"
#include "../lib/libc/unistd.h"

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    printf("ZurichOS 0.1.0 i686\n");
    return 0;
}
