/* ps - process status */

#include "../lib/libc/stdio.h"
#include "../lib/libc/unistd.h"

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    printf("  PID  NAME\n");
    printf("-----  --------\n");
    printf("  %3d  ps\n", getpid());
    printf("\n(Full process list requires /proc filesystem)\n");
    return 0;
}
