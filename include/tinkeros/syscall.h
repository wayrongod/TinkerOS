#ifndef TINKEROS_SYSCALL_ABI_H
#define TINKEROS_SYSCALL_ABI_H

#include <stdint.h>

#define SYS_WRITE 1
#define SYS_EXIT 2
#define SYS_READ 3
#define SYS_OPEN 4
#define SYS_CLOSE 5
#define SYS_LSEEK 6
#define SYS_GETPID 7
#define SYS_YIELD 8
#define SYS_SPAWN 9
#define SYS_READDIR 10
#define SYS_GETPROC 11
#define SYS_MKDIR 12
#define SYS_CREATE 13
#define SYS_REMOVE 14
#define SYS_CLEAR 15
#define SYS_FORK 16
#define SYS_EXEC 17
#define SYS_WAITPID 18
#define SYS_GETPPID 19
#define SYS_PIPE 20
#define SYS_DUP2 21
#define SYS_KILL 22
#define SYS_SIGNAL 23
#define SYS_SIGRETURN 24
#define SYS_PAUSE 25
#define SYS_POLL 26
#define SYS_SELECT 27

#define SIGHUP 1
#define SIGINT 2
#define SIGQUIT 3
#define SIGKILL 9
#define SIGTERM 15
#define SIGCHLD 17
#define SIGCONT 18
#define SIGSTOP 19

#define POLLIN 1
#define POLLOUT 4
#define POLLERR 8
#define POLLHUP 16
#define POLLNVAL 32

#define NSIG 32
#define SIG_DFL 0
#define SIG_IGN 1

#define TINKER_WAIT_NOHANG 1

#define TINKER_OPEN_READ 0
#define TINKER_OPEN_WRITE 1
#define TINKER_OPEN_CREATE 2
#define TINKER_OPEN_TRUNC 4
#define TINKER_OPEN_APPEND 8

#define TINKER_SEEK_SET 0
#define TINKER_SEEK_CUR 1
#define TINKER_SEEK_END 2

#define TINKER_PROCESS_FREE 0
#define TINKER_PROCESS_READY 1
#define TINKER_PROCESS_RUNNING 2
#define TINKER_PROCESS_WAITING 3
#define TINKER_PROCESS_EXITED 4

#define TINKER_ATTR_DIRECTORY 0x10

struct pollfd {
    int fd;
    short events;
    short revents;
};

struct tinker_timeval {
    long tv_sec;
    long tv_usec;
};

#define FD_SETSIZE 64

struct tinker_fd_set {
    uint64_t bits[FD_SETSIZE / 64];
};

struct tinker_dirent {
    char name[64];
    uint32_t size;
    uint32_t attr;
};

struct tinker_procinfo {
    int pid;
    int state;
    char name[32];
    uint64_t pml4;
};

#endif
