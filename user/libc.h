#ifndef TINKEROS_USER_LIBC_H
#define TINKEROS_USER_LIBC_H

#include <stddef.h>
#include <stdint.h>

#include <tinkeros/syscall.h>

long sys_write(int fd, const void *buffer, size_t count);
long sys_read(int fd, void *buffer, size_t count);
long sys_open(const char *path, int flags);
long sys_close(int fd);
long sys_lseek(int fd, long offset, int whence);
long sys_getpid(void);
long sys_yield(void);
long sys_spawn(const char *path, char *const argv[], int wait);
long sys_fork(void);
long sys_exec(const char *path, char *const argv[]);
long sys_waitpid(int pid, int *status, int options);
long sys_getppid(void);
long sys_pipe(int fds[2]);
long sys_dup2(int oldfd, int newfd);

typedef void (*sig_handler_t)(int);
long sys_kill(int pid, int sig);
long sys_signal(int sig, sig_handler_t handler);
long sys_pause(void);
long sys_poll(struct pollfd *fds, unsigned long nfds, long timeout_ms);
long sys_select(int nfds, struct tinker_fd_set *readfds,
                struct tinker_fd_set *writefds,
                struct tinker_fd_set *exceptfds,
                struct tinker_timeval *timeout);
long sys_readdir(const char *path, size_t index, struct tinker_dirent *out);
long sys_getproc(size_t index, struct tinker_procinfo *out);
long sys_mkdir(const char *path);
long sys_create(const char *path);
long sys_remove(const char *path);
long sys_clear(void);
void sys_exit(int code) __attribute__((noreturn));

void *memset(void *destination, int value, size_t count);
void *memcpy(void *destination, const void *source, size_t count);
size_t strlen(const char *string);
int strcmp(const char *left, const char *right);
int strncmp(const char *left, const char *right, size_t count);
char *strcpy(char *destination, const char *source);
char *strncpy(char *destination, const char *source, size_t count);

void putchar(char character);
void puts(const char *string);
void print_uint(uint64_t value);
void print_hex(uint64_t value);
int read_line(char *buffer, size_t capacity);

#endif
