#ifndef _SYSCALL_INTERNAL_H
#define _SYSCALL_INTERNAL_H

#include <stdint.h>
#include <kernel/process.h>

#define MAX_FDS MAX_FDS_PER_PROC
#define FD_STDIN  0
#define FD_STDOUT 1
#define FD_STDERR 2

typedef int32_t (*syscall_handler_t)(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t);

fd_entry_t *get_fd_table(void);
int alloc_fd(void);
void free_fd(int fd);
int validate_user_ptr(uint32_t ptr, uint32_t size);
int validate_user_string(uint32_t ptr, uint32_t max_len);

int32_t sys_exit(uint32_t status, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4);
int32_t sys_read(uint32_t fd, uint32_t buf, uint32_t count, uint32_t arg3, uint32_t arg4);
int32_t sys_write(uint32_t fd, uint32_t buf, uint32_t count, uint32_t arg3, uint32_t arg4);
int32_t sys_open(uint32_t path, uint32_t flags, uint32_t mode, uint32_t arg3, uint32_t arg4);
int32_t sys_close(uint32_t fd, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4);
int32_t sys_lseek(uint32_t fd, uint32_t offset, uint32_t whence, uint32_t arg3, uint32_t arg4);
int32_t sys_stat(uint32_t path, uint32_t stat_buf, uint32_t arg2, uint32_t arg3, uint32_t arg4);

int32_t sys_getpid(uint32_t arg0, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4);
int32_t sys_fork(uint32_t arg0, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4);
int32_t sys_exec(uint32_t path, uint32_t argv, uint32_t arg2, uint32_t arg3, uint32_t arg4);
int32_t sys_waitpid(uint32_t pid, uint32_t status, uint32_t options, uint32_t arg3, uint32_t arg4);
int32_t sys_kill(uint32_t pid, uint32_t sig, uint32_t arg2, uint32_t arg3, uint32_t arg4);
int32_t sys_getppid(uint32_t arg0, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4);
int32_t sys_setpgid(uint32_t pid, uint32_t pgid, uint32_t arg2, uint32_t arg3, uint32_t arg4);
int32_t sys_getpgid(uint32_t pid, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4);
int32_t sys_sigaction(uint32_t sig, uint32_t handler, uint32_t oldact, uint32_t arg3, uint32_t arg4);
int32_t sys_sigprocmask(uint32_t how, uint32_t set, uint32_t oldset, uint32_t arg3, uint32_t arg4);
int32_t sys_pipe(uint32_t pipefd, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4);
int32_t sys_shmget(uint32_t key, uint32_t size, uint32_t arg2, uint32_t arg3, uint32_t arg4);
int32_t sys_shmat(uint32_t shmid, uint32_t vaddr, uint32_t arg2, uint32_t arg3, uint32_t arg4);
int32_t sys_shmdt(uint32_t addr, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4);
int32_t sys_msgget(uint32_t key, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4);
int32_t sys_msgsnd(uint32_t msqid, uint32_t msgp, uint32_t msgsz, uint32_t mtype, uint32_t arg4);
int32_t sys_msgrcv(uint32_t msqid, uint32_t msgp, uint32_t msgsz, uint32_t mtype, uint32_t arg4);
int32_t sys_mmap_handler(uint32_t addr, uint32_t length, uint32_t prot, uint32_t flags, uint32_t fd);
int32_t sys_munmap_handler(uint32_t addr, uint32_t length, uint32_t arg2, uint32_t arg3, uint32_t arg4);
int32_t sys_mprotect_handler(uint32_t addr, uint32_t length, uint32_t prot, uint32_t arg3, uint32_t arg4);
int32_t sys_brk_handler(uint32_t addr, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4);
int32_t sys_getdents(uint32_t fd, uint32_t buf, uint32_t count, uint32_t arg3, uint32_t arg4);
int32_t sys_chdir(uint32_t path, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4);
int32_t sys_getcwd(uint32_t buf, uint32_t size, uint32_t arg2, uint32_t arg3, uint32_t arg4);
int32_t sys_mkdir(uint32_t path, uint32_t mode, uint32_t arg2, uint32_t arg3, uint32_t arg4);
int32_t sys_rmdir(uint32_t path, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4);
int32_t sys_unlink(uint32_t path, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4);

int32_t sys_socket(uint32_t domain, uint32_t type, uint32_t protocol, uint32_t arg3, uint32_t arg4);
int32_t sys_bind(uint32_t sockfd, uint32_t addr, uint32_t addrlen, uint32_t arg3, uint32_t arg4);
int32_t sys_listen(uint32_t sockfd, uint32_t backlog, uint32_t arg2, uint32_t arg3, uint32_t arg4);
int32_t sys_accept(uint32_t sockfd, uint32_t addr, uint32_t addrlen, uint32_t arg3, uint32_t arg4);
int32_t sys_connect(uint32_t sockfd, uint32_t addr, uint32_t addrlen, uint32_t arg3, uint32_t arg4);
int32_t sys_send(uint32_t sockfd, uint32_t buf, uint32_t len, uint32_t flags, uint32_t arg4);
int32_t sys_recv(uint32_t sockfd, uint32_t buf, uint32_t len, uint32_t flags, uint32_t arg4);
int32_t sys_closesock(uint32_t sockfd, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4);
int32_t sys_shutdown(uint32_t sockfd, uint32_t how, uint32_t arg2, uint32_t arg3, uint32_t arg4);
int32_t sys_getsockname(uint32_t sockfd, uint32_t addr, uint32_t addrlen, uint32_t arg3, uint32_t arg4);
int32_t sys_getpeername(uint32_t sockfd, uint32_t addr, uint32_t addrlen, uint32_t arg3, uint32_t arg4);
int32_t sys_setsockopt(uint32_t sockfd, uint32_t level, uint32_t optname, uint32_t optval, uint32_t optlen);
int32_t sys_getsockopt(uint32_t sockfd, uint32_t level, uint32_t optname, uint32_t optval, uint32_t optlen);
int32_t sys_select(uint32_t nfds, uint32_t readfds, uint32_t writefds, uint32_t exceptfds, uint32_t timeout);

int32_t sys_gui_getinfo(uint32_t buf, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4);
int32_t sys_gui_blit_wallpaper(uint32_t arg0, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4);
int32_t sys_gui_flip(uint32_t arg0, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4);
int32_t sys_gui_mouse(uint32_t buf, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4);
int32_t sys_gui_mouse_event(uint32_t buf, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4);
int32_t sys_gui_key_event(uint32_t buf, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4);
int32_t sys_gui_rtc(uint32_t buf, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4);
int32_t sys_gui_wallpaper(uint32_t path, uint32_t outbuf, uint32_t arg2, uint32_t arg3, uint32_t arg4);
int32_t sys_gui_yield(uint32_t arg0, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4);
int32_t sys_gui_setmode(uint32_t mode, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4);
int32_t sys_gui_draw_char(uint32_t x, uint32_t y, uint32_t ch, uint32_t fg, uint32_t bg);
int32_t sys_gui_draw_rect(uint32_t xy, uint32_t wh, uint32_t color, uint32_t mode, uint32_t arg4);
int32_t sys_gui_draw_string(uint32_t x, uint32_t y, uint32_t str, uint32_t fg, uint32_t bg);
int32_t sys_gui_draw_line(uint32_t x, uint32_t y, uint32_t len, uint32_t color, uint32_t dir);
int32_t sys_gui_draw_pixel(uint32_t x, uint32_t y, uint32_t color, uint32_t arg3, uint32_t arg4);
int32_t sys_gui_wm_init(uint32_t arg0, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4);
int32_t sys_gui_wm_redraw(uint32_t arg0, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4);
int32_t sys_gui_wm_event(uint32_t arg0, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4);
int32_t sys_gui_wm_fini(uint32_t arg0, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4);
int32_t sys_gui_wm_redraw_cursor(uint32_t arg0, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4);
int32_t sys_gui_blit(uint32_t src, uint32_t sw, uint32_t sh, uint32_t arg3, uint32_t arg4);

int32_t sys_gui_wm_pump(uint32_t arg0, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4);

int32_t sys_gui_win_create(uint32_t title, uint32_t x, uint32_t y, uint32_t w, uint32_t h);
int32_t sys_gui_win_blit(uint32_t win, uint32_t src, uint32_t sw, uint32_t sh, uint32_t arg4);
int32_t sys_gui_win_event(uint32_t win, uint32_t buf, uint32_t arg2, uint32_t arg3, uint32_t arg4);
int32_t sys_gui_win_close(uint32_t win, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4);
int32_t sys_gui_win_set_title(uint32_t win, uint32_t title, uint32_t arg2, uint32_t arg3, uint32_t arg4);
int32_t sys_gui_win_focus(uint32_t win, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4);
int32_t sys_gui_win_fill(uint32_t win, uint32_t xy, uint32_t wh, uint32_t color, uint32_t arg4);
int32_t sys_gui_win_text(uint32_t win, uint32_t xy, uint32_t str, uint32_t fg, uint32_t bg);
int32_t sys_gui_win_begin(uint32_t win, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4);
int32_t sys_gui_win_end(uint32_t win, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4);

int32_t sys_http_get(uint32_t url, uint32_t out, uint32_t max_len, uint32_t arg3, uint32_t arg4);

int32_t sys_http_stream_open(uint32_t ip, uint32_t port, uint32_t path, uint32_t arg3, uint32_t arg4);
int32_t sys_http_stream_read(uint32_t handle, uint32_t buf, uint32_t len, uint32_t arg3, uint32_t arg4);
int32_t sys_http_stream_close(uint32_t handle, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4);

int32_t sys_audio_stream_start(uint32_t rate, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4);
int32_t sys_audio_stream_feed(uint32_t buf, uint32_t len, uint32_t arg2, uint32_t arg3, uint32_t arg4);
int32_t sys_audio_stream_stop(uint32_t arg0, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4);
int32_t sys_audio_stream_free(uint32_t arg0, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4);
int32_t sys_audio_stream_pos(uint32_t arg0, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4);

int32_t sys_get_ticks(uint32_t arg0, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4);
int32_t sys_sleep(uint32_t ms, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4);

int syscall_gui_is_wm_active(void);
void gui_resume_shell(void);

#endif
