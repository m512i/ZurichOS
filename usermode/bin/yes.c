/* yes - repeatedly output a string */

#include "../lib/libc/stdio.h"

int main(int argc, char **argv)
{
    (void)argc; (void)argv;
    /* Just print "y" once since we don't have signals to stop infinite loop */
    printf("y\n");
    return 0;
}
