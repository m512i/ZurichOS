#ifndef _UNISTD_H
#define _UNISTD_H

#include <stdint.h>

#ifndef NULL
#define NULL ((void *)0)
#endif

typedef int32_t pid_t;
typedef uint32_t size_t;
typedef int32_t ssize_t;
typedef int32_t off_t;


#define STDIN_FILENO  0
#define STDOUT_FILENO 1
#define STDERR_FILENO 2


void _exit(int status) __attribute__((noreturn));
pid_t getpid(void);
pid_t getppid(void);
pid_t fork(void);
int execv(const char *path, char *const argv[]);
pid_t waitpid(pid_t pid, int *status, int options);
int kill(pid_t pid, int sig);


ssize_t read(int fd, void *buf, size_t count);
ssize_t write(int fd, const void *buf, size_t count);
int open(const char *path, int flags);
int close(int fd);
off_t lseek(int fd, off_t offset, int whence);
int getdents(const char *path, void *buf, size_t count);
int chdir(const char *path);
char *getcwd(char *buf, size_t size);
int mkdir(const char *path, int mode);
int rmdir(const char *path);
int unlink(const char *path);

void *sbrk(int increment);


int pipe(int pipefd[2]);


unsigned int sleep(unsigned int seconds);

#endif
