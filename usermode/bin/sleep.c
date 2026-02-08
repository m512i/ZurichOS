/* sleep - pause for a number of seconds */

#include "../lib/libc/stdio.h"
#include "../lib/libc/stdlib.h"
#include "../lib/libc/unistd.h"

int main(int argc, char **argv)
{
    if (argc < 2) {
        printf("Usage: sleep <seconds>\n");
        return 1;
    }
    int secs = atoi(argv[1]);
    sleep((unsigned int)secs);
    return 0;
}
