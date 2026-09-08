/* pwd - print working directory */

#include "../lib/libc/stdio.h"
#include "../lib/libc/unistd.h"

int main(int argc, char **argv)
{
    (void)argc; (void)argv;
    char buf[256];
    if (getcwd(buf, sizeof(buf))) {
        printf("%s\n", buf);
        return 0;
    }
    printf("pwd: cannot get current directory\n");
    return 1;
}
