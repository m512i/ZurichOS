#ifndef _SYSCALL_H
#define _SYSCALL_H

#include <stdint.h>

#define SYS_EXIT        0
#define SYS_READ        1
#define SYS_WRITE       2
#define SYS_OPEN        3
#define SYS_CLOSE       4
#define SYS_GETPID      5
#define SYS_LSEEK       6
#define SYS_STAT        7
#define SYS_FORK        8
#define SYS_EXEC        9
#define SYS_WAITPID     10
#define SYS_KILL        11
#define SYS_GETPPID     12
#define SYS_SETPGID     13
#define SYS_GETPGID     14
#define SYS_SIGACTION   15
#define SYS_SIGPROCMASK 16
#define SYS_PIPE        17
#define SYS_SHMGET      18
#define SYS_SHMAT       19
#define SYS_SHMDT       20
#define SYS_MSGGET      21
#define SYS_MSGSND      22
#define SYS_MSGRCV      23
#define SYS_MMAP        24
#define SYS_MUNMAP      25
#define SYS_MPROTECT    26
#define SYS_BRK         27
#define SYS_GETDENTS    28
#define SYS_CHDIR       29
#define SYS_GETCWD      30
#define SYS_MKDIR       31
#define SYS_RMDIR       32
#define SYS_UNLINK      33

#define SYS_GUI_GETINFO 100
#define SYS_GUI_BLIT_WP 101
#define SYS_GUI_FLIP    102
#define SYS_GUI_KEY_EVT 105
#define SYS_GUI_SETMODE 109
#define SYS_GUI_BLIT    120
#define SYS_GET_TICKS   121
#define SYS_SLEEP       122
#define SYS_GUI_WM_PUMP       127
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

static inline int _syscall0(int num)
{
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(num) : "memory");
    return ret;
}

static inline int _syscall1(int num, int a1)
{
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(num), "b"(a1) : "memory");
    return ret;
}

static inline int _syscall2(int num, int a1, int a2)
{
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(num), "b"(a1), "c"(a2) : "memory");
    return ret;
}

static inline int _syscall3(int num, int a1, int a2, int a3)
{
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(num), "b"(a1), "c"(a2), "d"(a3) : "memory");
    return ret;
}

static inline int _syscall5(int num, int a1, int a2, int a3, int a4, int a5)
{
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret)
                     : "a"(num), "b"(a1), "c"(a2), "d"(a3), "S"(a4), "D"(a5)
                     : "memory");
    return ret;
}

#endif
