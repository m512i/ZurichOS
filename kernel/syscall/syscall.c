/* Syscall Interface
 * Core syscall handler and dispatch table
 */

#include <kernel/kernel.h>
#include <kernel/process.h>
#include <syscall/syscall.h>
#include <syscall/syscall_internal.h>
#include <arch/x86/idt.h>
#include <mm/vmm.h>

#define SYS_EXIT    0
#define SYS_READ    1
#define SYS_WRITE   2
#define SYS_OPEN    3
#define SYS_CLOSE   4
#define SYS_GETPID  5
#define SYS_LSEEK   6
#define SYS_STAT    7
#define SYS_FORK    8
#define SYS_EXEC    9
#define SYS_WAITPID 10
#define SYS_KILL    11
#define SYS_GETPPID 12
#define SYS_SETPGID 13
#define SYS_GETPGID 14
#define SYS_SIGACTION 15
#define SYS_SIGPROCMASK 16
#define SYS_PIPE    17
#define SYS_SHMGET  18
#define SYS_SHMAT   19
#define SYS_SHMDT   20
#define SYS_MSGGET  21
#define SYS_MSGSND  22
#define SYS_MSGRCV  23
#define SYS_MMAP    24
#define SYS_MUNMAP  25
#define SYS_MPROTECT 26
#define SYS_BRK     27
#define SYS_GETDENTS 28
#define SYS_CHDIR   29
#define SYS_GETCWD  30
#define SYS_MKDIR   31
#define SYS_RMDIR   32
#define SYS_UNLINK  33
#define SYS_SOCKET  50
#define SYS_BIND    51
#define SYS_LISTEN  52
#define SYS_ACCEPT  53
#define SYS_CONNECT 54
#define SYS_SEND    55
#define SYS_RECV    56
#define SYS_CLOSESOCK 57
#define SYS_SENDTO  58
#define SYS_RECVFROM 59
#define SYS_SHUTDOWN 60
#define SYS_GETSOCKNAME 61
#define SYS_GETPEERNAME 62
#define SYS_SETSOCKOPT 63
#define SYS_GETSOCKOPT 64
#define SYS_SELECT  65
#define SYS_GUI_GETINFO    100
#define SYS_GUI_BLIT_WP    101
#define SYS_GUI_FLIP       102
#define SYS_GUI_MOUSE      103
#define SYS_GUI_MOUSE_EVT  104
#define SYS_GUI_KEY_EVT    105
#define SYS_GUI_RTC        106
#define SYS_GUI_WALLPAPER  107
#define SYS_GUI_YIELD      108
#define SYS_GUI_SETMODE    109
#define SYS_GUI_DRAW_CHAR  110
#define SYS_GUI_DRAW_RECT  111
#define SYS_GUI_DRAW_STR   112
#define SYS_GUI_DRAW_LINE  113
#define SYS_GUI_DRAW_PIXEL 114
#define SYS_GUI_WM_INIT    115
#define SYS_GUI_WM_REDRAW  116
#define SYS_GUI_WM_EVENT   117
#define SYS_GUI_WM_FINI    118
#define SYS_GUI_WM_CURSOR  119
#define SYS_GUI_BLIT       120
#define SYS_GET_TICKS      121
#define SYS_SLEEP          122
#define SYS_GUI_WM_PUMP        127
#define SYS_GUI_WIN_CREATE    128
#define SYS_GUI_WIN_BLIT      129
#define SYS_GUI_WIN_EVENT     130
#define SYS_GUI_WIN_CLOSE     131
#define SYS_GUI_WIN_SET_TITLE 132
#define SYS_GUI_WIN_FOCUS     133
#define SYS_HTTP_GET          134
#define SYS_GUI_WIN_FILL      135
#define SYS_GUI_WIN_TEXT      136
#define SYS_GUI_WIN_BEGIN     137
#define SYS_GUI_WIN_END       138
#define SYS_HTTP_STREAM_OPEN  139
#define SYS_HTTP_STREAM_READ  140
#define SYS_HTTP_STREAM_CLOSE 141
#define SYS_AUDIO_STREAM_START 142
#define SYS_AUDIO_STREAM_FEED  143
#define SYS_AUDIO_STREAM_STOP  144
#define SYS_AUDIO_STREAM_FREE  145
#define SYS_AUDIO_STREAM_POS   146
#define MAX_SYSCALL 147

fd_entry_t *get_fd_table(void)
{
    process_t *proc = process_current();
    if (proc) {
        return proc->fd_table;
    }
    return NULL;
}

int alloc_fd(void)
{
    fd_entry_t *fd_table = get_fd_table();
    if (!fd_table) return -1;

    for (int i = 3; i < MAX_FDS; i++) {
        if (!fd_table[i].in_use) {
            fd_table[i].in_use = 1;
            fd_table[i].offset = 0;
            return i;
        }
    }
    return -1;
}

void free_fd(int fd)
{
    fd_entry_t *fd_table = get_fd_table();
    if (!fd_table) return;

    if (fd >= 3 && fd < MAX_FDS) {
        fd_table[fd].node = NULL;
        fd_table[fd].offset = 0;
        fd_table[fd].flags = 0;
        fd_table[fd].in_use = 0;
    }
}

int validate_user_ptr(uint32_t ptr, uint32_t size)
{
    if (ptr == 0) return 0;
    if (ptr >= 0xC0000000) return 0;
    if (ptr + size < ptr) return 0;
    if (ptr + size >= 0xC0000000) return 0;

    uint32_t start_page = ptr & 0xFFFFF000;
    uint32_t end_page = (ptr + size - 1) & 0xFFFFF000;

    for (uint32_t page = start_page; page <= end_page; page += 0x1000) {
        if (!vmm_is_mapped(page)) {
            return 0;
        }
    }

    return 1;
}

int validate_user_string(uint32_t ptr, uint32_t max_len)
{
    if (ptr == 0) return 0;
    if (ptr >= 0xC0000000) return 0;

    char *str = (char *)ptr;
    for (uint32_t i = 0; i < max_len; i++) {
        uint32_t addr = ptr + i;
        if (addr >= 0xC0000000) return 0;

        if ((addr & 0xFFF) == 0) {
            if (!vmm_is_mapped(addr & 0xFFFFF000)) {
                return 0;
            }
        }

        if (str[i] == '\0') {
            return 1;
        }
    }

    return 0;
}

static syscall_handler_t syscall_table[MAX_SYSCALL] = {
    [SYS_EXIT]   = sys_exit,
    [SYS_READ]   = sys_read,
    [SYS_WRITE]  = sys_write,
    [SYS_OPEN]   = sys_open,
    [SYS_CLOSE]  = sys_close,
    [SYS_GETPID] = sys_getpid,
    [SYS_LSEEK]  = sys_lseek,
    [SYS_STAT]   = sys_stat,
    [SYS_FORK]   = sys_fork,
    [SYS_EXEC]   = sys_exec,
    [SYS_WAITPID] = sys_waitpid,
    [SYS_KILL]   = sys_kill,
    [SYS_GETPPID] = sys_getppid,
    [SYS_SETPGID] = sys_setpgid,
    [SYS_GETPGID] = sys_getpgid,
    [SYS_SIGACTION] = sys_sigaction,
    [SYS_SIGPROCMASK] = sys_sigprocmask,
    [SYS_PIPE]   = sys_pipe,
    [SYS_SHMGET] = sys_shmget,
    [SYS_SHMAT]  = sys_shmat,
    [SYS_SHMDT]  = sys_shmdt,
    [SYS_MSGGET] = sys_msgget,
    [SYS_MSGSND] = sys_msgsnd,
    [SYS_MSGRCV] = sys_msgrcv,
    [SYS_MMAP]   = sys_mmap_handler,
    [SYS_MUNMAP] = sys_munmap_handler,
    [SYS_MPROTECT] = sys_mprotect_handler,
    [SYS_BRK]    = sys_brk_handler,
    [SYS_GETDENTS] = sys_getdents,
    [SYS_CHDIR]  = sys_chdir,
    [SYS_GETCWD] = sys_getcwd,
    [SYS_MKDIR]  = sys_mkdir,
    [SYS_RMDIR]  = sys_rmdir,
    [SYS_UNLINK] = sys_unlink,
    [SYS_SOCKET] = sys_socket,
    [SYS_BIND]   = sys_bind,
    [SYS_LISTEN] = sys_listen,
    [SYS_ACCEPT] = sys_accept,
    [SYS_CONNECT] = sys_connect,
    [SYS_SEND]   = sys_send,
    [SYS_RECV]   = sys_recv,
    [SYS_CLOSESOCK] = sys_closesock,
    [SYS_SHUTDOWN] = sys_shutdown,
    [SYS_GETSOCKNAME] = sys_getsockname,
    [SYS_GETPEERNAME] = sys_getpeername,
    [SYS_SETSOCKOPT] = sys_setsockopt,
    [SYS_GETSOCKOPT] = sys_getsockopt,
    [SYS_SELECT] = sys_select,
    [SYS_GUI_GETINFO]   = sys_gui_getinfo,
    [SYS_GUI_BLIT_WP]   = sys_gui_blit_wallpaper,
    [SYS_GUI_FLIP]      = sys_gui_flip,
    [SYS_GUI_MOUSE]     = sys_gui_mouse,
    [SYS_GUI_MOUSE_EVT] = sys_gui_mouse_event,
    [SYS_GUI_KEY_EVT]   = sys_gui_key_event,
    [SYS_GUI_RTC]       = sys_gui_rtc,
    [SYS_GUI_WALLPAPER] = sys_gui_wallpaper,
    [SYS_GUI_YIELD]     = sys_gui_yield,
    [SYS_GUI_SETMODE]   = sys_gui_setmode,
    [SYS_GUI_DRAW_CHAR] = sys_gui_draw_char,
    [SYS_GUI_DRAW_RECT] = sys_gui_draw_rect,
    [SYS_GUI_DRAW_STR]  = sys_gui_draw_string,
    [SYS_GUI_DRAW_LINE] = sys_gui_draw_line,
    [SYS_GUI_DRAW_PIXEL] = sys_gui_draw_pixel,
    [SYS_GUI_WM_INIT]    = sys_gui_wm_init,
    [SYS_GUI_WM_REDRAW]  = sys_gui_wm_redraw,
    [SYS_GUI_WM_EVENT]   = sys_gui_wm_event,
    [SYS_GUI_WM_FINI]    = sys_gui_wm_fini,
    [SYS_GUI_WM_CURSOR]  = sys_gui_wm_redraw_cursor,
    [SYS_GUI_BLIT]     = sys_gui_blit,
    [SYS_GET_TICKS]    = sys_get_ticks,
    [SYS_SLEEP]        = sys_sleep,
    [SYS_GUI_WM_PUMP]       = sys_gui_wm_pump,
    [SYS_GUI_WIN_CREATE]    = sys_gui_win_create,
    [SYS_GUI_WIN_BLIT]      = sys_gui_win_blit,
    [SYS_GUI_WIN_EVENT]     = sys_gui_win_event,
    [SYS_GUI_WIN_CLOSE]     = sys_gui_win_close,
    [SYS_GUI_WIN_SET_TITLE] = sys_gui_win_set_title,
    [SYS_GUI_WIN_FOCUS]     = sys_gui_win_focus,
    [SYS_HTTP_GET]          = sys_http_get,
    [SYS_GUI_WIN_FILL]      = sys_gui_win_fill,
    [SYS_GUI_WIN_TEXT]      = sys_gui_win_text,
    [SYS_GUI_WIN_BEGIN]     = sys_gui_win_begin,
    [SYS_GUI_WIN_END]       = sys_gui_win_end,
    [SYS_HTTP_STREAM_OPEN]  = sys_http_stream_open,
    [SYS_HTTP_STREAM_READ]  = sys_http_stream_read,
    [SYS_HTTP_STREAM_CLOSE] = sys_http_stream_close,
    [SYS_AUDIO_STREAM_START] = sys_audio_stream_start,
    [SYS_AUDIO_STREAM_FEED]  = sys_audio_stream_feed,
    [SYS_AUDIO_STREAM_STOP]  = sys_audio_stream_stop,
    [SYS_AUDIO_STREAM_FREE]  = sys_audio_stream_free,
    [SYS_AUDIO_STREAM_POS]   = sys_audio_stream_pos,
};

static void syscall_handler(registers_t *regs)
{
    uint32_t syscall_num = regs->eax;

    if (syscall_num >= MAX_SYSCALL || !syscall_table[syscall_num]) {
        regs->eax = (uint32_t)-1;
        return;
    }

    uint32_t arg0 = regs->ebx;
    uint32_t arg1 = regs->ecx;
    uint32_t arg2 = regs->edx;
    uint32_t arg3 = regs->esi;
    uint32_t arg4 = regs->edi;
    int32_t result = syscall_table[syscall_num](arg0, arg1, arg2, arg3, arg4);

    regs->eax = (uint32_t)result;
}

void syscall_init(void)
{
    register_interrupt_handler(0x80, syscall_handler);
}
