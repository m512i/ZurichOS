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

#endif
