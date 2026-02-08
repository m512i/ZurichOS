/* startx - Launch the GUI desktop */

#include <gui/gui.h>
#include <drivers/vga.h>
#include <drivers/framebuffer.h>
#include <drivers/serial.h>

void cmd_startx(int argc, char **argv)
{
    (void)argc; (void)argv;

    if (!fb_is_available()) {
        vga_puts("startx: framebuffer not available\n");
        return;
    }

    vga_puts("Starting GUI desktop...\n");
    serial_puts("[GUI] startx called\n");

    gui_init();
    gui_terminal_create(80, 40, 0, 0);
    gui_run();
}
