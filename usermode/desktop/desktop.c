/* ZurichOS Usermode Desktop Environment
 * Runs in Ring 3 as a thin event loop.
 * All window management, drawing, and app logic is delegated to the
 * kernel's existing GUI subsystem via high-level syscalls.
 * This keeps Terminal, File Manager, System Monitor, and About
 * working exactly as they do in the kernel-mode DE.
 */

typedef unsigned int uint32_t;
typedef int int32_t;



static inline int _sc0(int num)
{
    int r;
    __asm__ volatile("int $0x80" : "=a"(r) : "a"(num) : "memory");
    return r;
}


#define SYS_EXIT           0
#define SYS_GUI_WM_INIT   115
#define SYS_GUI_WM_REDRAW 116
#define SYS_GUI_WM_EVENT  117
#define SYS_GUI_WM_FINI   118
#define SYS_GUI_WM_CURSOR 119
#define SYS_GUI_YIELD     108

int main(int argc, char **argv)
{
    (void)argc; (void)argv;

    
    _sc0(SYS_GUI_WM_INIT);

    
    _sc0(SYS_GUI_WM_REDRAW);

    
    for (;;) {
        
        int status = _sc0(SYS_GUI_WM_EVENT);

        int needs_redraw  = (status & 1);
        int running       = (status & 2);
        int had_events    = (status & 4);
        int cursor_only   = (status & 8);

        if (!running) break;

        if (needs_redraw) {
            _sc0(SYS_GUI_WM_REDRAW);
        } else if (cursor_only) {
            
            _sc0(SYS_GUI_WM_CURSOR);
        }

        
        if (!had_events && !cursor_only) {
            _sc0(SYS_GUI_YIELD);
        }
    }

    
    _sc0(SYS_GUI_WM_FINI);

    
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_EXIT), "b"(0) : "memory");

    return 0;
}
