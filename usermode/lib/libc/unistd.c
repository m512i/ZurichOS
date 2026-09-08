#include "unistd.h"
#include "syscall.h"

void _exit(int status)
{
    _syscall1(SYS_EXIT, status);
    __builtin_unreachable();
}

pid_t getpid(void)
{
    return (pid_t)_syscall0(SYS_GETPID);
}

pid_t getppid(void)
{
    return (pid_t)_syscall0(SYS_GETPPID);
}

pid_t fork(void)
{
    return (pid_t)_syscall0(SYS_FORK);
}

int execv(const char *path, char *const argv[])
{
    return _syscall3(SYS_EXEC, (int)path, (int)argv, 0);
}

pid_t waitpid(pid_t pid, int *status, int options)
{
    return (pid_t)_syscall3(SYS_WAITPID, (int)pid, (int)status, options);
}

int kill(pid_t pid, int sig)
{
    return _syscall2(SYS_KILL, (int)pid, sig);
}

ssize_t read(int fd, void *buf, size_t count)
{
    return (ssize_t)_syscall3(SYS_READ, fd, (int)buf, (int)count);
}

ssize_t write(int fd, const void *buf, size_t count)
{
    return (ssize_t)_syscall3(SYS_WRITE, fd, (int)buf, (int)count);
}

int open(const char *path, int flags)
{
    return _syscall3(SYS_OPEN, (int)path, flags, 0);
}

int close(int fd)
{
    return _syscall1(SYS_CLOSE, fd);
}

off_t lseek(int fd, off_t offset, int whence)
{
    return (off_t)_syscall3(SYS_LSEEK, fd, (int)offset, whence);
}

int getdents(const char *path, void *buf, size_t count)
{
    return _syscall3(SYS_GETDENTS, (int)path, (int)buf, (int)count);
}

int chdir(const char *path)
{
    return _syscall1(SYS_CHDIR, (int)path);
}

char *getcwd(char *buf, size_t size)
{
    int ret = _syscall2(SYS_GETCWD, (int)buf, (int)size);
    if (ret < 0) return NULL;
    return buf;
}

int mkdir(const char *path, int mode)
{
    return _syscall2(SYS_MKDIR, (int)path, mode);
}

int rmdir(const char *path)
{
    return _syscall1(SYS_RMDIR, (int)path);
}

int unlink(const char *path)
{
    return _syscall1(SYS_UNLINK, (int)path);
}

static uint32_t _brk_current = 0;

void *sbrk(int increment)
{
    if (_brk_current == 0) {
        
        _brk_current = (uint32_t)_syscall1(SYS_BRK, 0);
        if (_brk_current == 0) return (void *)-1;
    }

    if (increment == 0) return (void *)_brk_current;

    uint32_t old_brk = _brk_current;
    uint32_t new_brk = old_brk + (uint32_t)increment;
    int result = _syscall1(SYS_BRK, (int)new_brk);
    if (result < 0) return (void *)-1;

    _brk_current = new_brk;
    return (void *)old_brk;
}

int pipe(int pipefd[2])
{
    return _syscall1(SYS_PIPE, (int)pipefd);
}

unsigned int sleep(unsigned int seconds)
{
    
    for (unsigned int i = 0; i < seconds; i++) {
        for (volatile unsigned int j = 0; j < 10000000; j++);
    }
    return 0;
}
