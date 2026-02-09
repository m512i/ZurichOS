#include <gui/gui.h>
#include <kernel/elf.h>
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

    
    serial_puts("[GUI] startx: trying usermode desktop\n");
    user_process_t *proc = elf_load_from_file("/disks/hda/bin/desktop");
    if (proc) {
        vga_puts("Starting usermode desktop (Ring 3)...\n");
        serial_puts("[GUI] Launching usermode desktop\n");
        elf_execute(proc);
        
        return;
    }

    
    serial_puts("[GUI] Usermode desktop not found, falling back to kernel GUI\n");
    vga_puts("Starting GUI desktop (kernel mode)...\n");

    gui_init();
    gui_terminal_create(80, 40, 0, 0);
    gui_run();
}
