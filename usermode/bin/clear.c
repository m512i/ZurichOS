/* clear - clear the terminal screen */

#include "../lib/libc/stdio.h"
#include "../lib/libc/unistd.h"

int main(int argc, char **argv)
{
    (void)argc; (void)argv;
    /* ANSI escape: clear screen + move cursor home */
    printf("\033[2J\033[H");
    return 0;
}
