#include "libc.h"

static inline long syscall6(long number, long arg1, long arg2, long arg3,
                            long arg4, long arg5, long arg6) {
    register long r10 __asm__("r10") = arg4;
    register long r8 __asm__("r8") = arg5;
    register long r9 __asm__("r9") = arg6;
    long result;

    __asm__ volatile("syscall"
                     : "=a"(result)
                     : "a"(number), "D"(arg1), "S"(arg2), "d"(arg3),
                       "r"(r10), "r"(r8), "r"(r9)
                     : "rcx", "r11", "memory");
    return result;
}

long sys_write(int fd, const void *buffer, size_t count) {
    return syscall6(SYS_WRITE, fd, (long)buffer, (long)count, 0, 0, 0);
}

long sys_read(int fd, void *buffer, size_t count) {
    return syscall6(SYS_READ, fd, (long)buffer, (long)count, 0, 0, 0);
}

long sys_open(const char *path, int flags) {
    return syscall6(SYS_OPEN, (long)path, flags, 0, 0, 0, 0);
}

long sys_close(int fd) {
    return syscall6(SYS_CLOSE, fd, 0, 0, 0, 0, 0);
}

long sys_lseek(int fd, long offset, int whence) {
    return syscall6(SYS_LSEEK, fd, offset, whence, 0, 0, 0);
}

long sys_getpid(void) {
    return syscall6(SYS_GETPID, 0, 0, 0, 0, 0, 0);
}

long sys_yield(void) {
    return syscall6(SYS_YIELD, 0, 0, 0, 0, 0, 0);
}

long sys_spawn(const char *path, char *const argv[], int wait) {
    return syscall6(SYS_SPAWN, (long)path, (long)argv, wait, 0, 0, 0);
}

long sys_fork(void) {
    return syscall6(SYS_FORK, 0, 0, 0, 0, 0, 0);
}

long sys_exec(const char *path, char *const argv[]) {
    return syscall6(SYS_EXEC, (long)path, (long)argv, 0, 0, 0, 0);
}

long sys_waitpid(int pid, int *status, int options) {
    return syscall6(SYS_WAITPID, pid, (long)status, options, 0, 0, 0);
}

long sys_getppid(void) {
    return syscall6(SYS_GETPPID, 0, 0, 0, 0, 0, 0);
}

long sys_pipe(int fds[2]) {
    return syscall6(SYS_PIPE, (long)fds, 0, 0, 0, 0, 0);
}

long sys_dup2(int oldfd, int newfd) {
    return syscall6(SYS_DUP2, oldfd, newfd, 0, 0, 0, 0);
}

long sys_kill(int pid, int sig) {
    return syscall6(SYS_KILL, pid, sig, 0, 0, 0, 0);
}

long sys_signal(int sig, sig_handler_t handler) {
    return syscall6(SYS_SIGNAL, sig, (long)handler, 0, 0, 0, 0);
}

long sys_pause(void) {
    return syscall6(SYS_PAUSE, 0, 0, 0, 0, 0, 0);
}

long sys_poll(struct pollfd *fds, unsigned long nfds, long timeout_ms) {
    return syscall6(SYS_POLL, (long)fds, (long)nfds, timeout_ms, 0, 0, 0);
}

long sys_select(int nfds, struct tinker_fd_set *readfds,
                struct tinker_fd_set *writefds,
                struct tinker_fd_set *exceptfds,
                struct tinker_timeval *timeout) {
    return syscall6(SYS_SELECT, nfds, (long)readfds, (long)writefds,
                    (long)exceptfds, (long)timeout, 0);
}

long sys_readdir(const char *path, size_t index, struct tinker_dirent *out) {
    return syscall6(SYS_READDIR, (long)path, (long)index, (long)out, 0, 0, 0);
}

long sys_getproc(size_t index, struct tinker_procinfo *out) {
    return syscall6(SYS_GETPROC, (long)index, (long)out, 0, 0, 0, 0);
}

long sys_mkdir(const char *path) {
    return syscall6(SYS_MKDIR, (long)path, 0, 0, 0, 0, 0);
}

long sys_create(const char *path) {
    return syscall6(SYS_CREATE, (long)path, 0, 0, 0, 0, 0);
}

long sys_remove(const char *path) {
    return syscall6(SYS_REMOVE, (long)path, 0, 0, 0, 0, 0);
}

long sys_clear(void) {
    return syscall6(SYS_CLEAR, 0, 0, 0, 0, 0, 0);
}

void sys_exit(int code) {
    for (;;) {
        syscall6(SYS_EXIT, code, 0, 0, 0, 0, 0);
    }
}

void *memset(void *destination, int value, size_t count) {
    uint8_t *bytes = (uint8_t *)destination;
    for (size_t i = 0; i < count; i++) {
        bytes[i] = (uint8_t)value;
    }
    return destination;
}

void *memcpy(void *destination, const void *source, size_t count) {
    uint8_t *dst = (uint8_t *)destination;
    const uint8_t *src = (const uint8_t *)source;
    for (size_t i = 0; i < count; i++) {
        dst[i] = src[i];
    }
    return destination;
}

size_t strlen(const char *string) {
    size_t length = 0;
    while (string[length] != '\0') {
        length++;
    }
    return length;
}

int strcmp(const char *left, const char *right) {
    while (*left != '\0' && *left == *right) {
        left++;
        right++;
    }
    return (unsigned char)*left - (unsigned char)*right;
}

int strncmp(const char *left, const char *right, size_t count) {
    for (size_t i = 0; i < count; i++) {
        unsigned char a = (unsigned char)left[i];
        unsigned char b = (unsigned char)right[i];
        if (a != b) {
            return a - b;
        }
        if (a == '\0') {
            return 0;
        }
    }
    return 0;
}

char *strcpy(char *destination, const char *source) {
    char *result = destination;
    while ((*destination++ = *source++) != '\0') {
    }
    return result;
}

char *strncpy(char *destination, const char *source, size_t count) {
    size_t i = 0;
    for (; i < count && source[i] != '\0'; i++) {
        destination[i] = source[i];
    }
    for (; i < count; i++) {
        destination[i] = '\0';
    }
    return destination;
}

void putchar(char character) {
    sys_write(1, &character, 1);
}

void puts(const char *string) {
    sys_write(1, string, strlen(string));
    putchar('\n');
}

void print_uint(uint64_t value) {
    char buffer[32];
    size_t length = 0;

    if (value == 0) {
        putchar('0');
        return;
    }

    while (value != 0) {
        buffer[length++] = (char)('0' + (value % 10));
        value /= 10;
    }
    while (length > 0) {
        putchar(buffer[--length]);
    }
}

void print_hex(uint64_t value) {
    const char *digits = "0123456789abcdef";
    char buffer[32];
    size_t length = 0;

    if (value == 0) {
        putchar('0');
        return;
    }

    while (value != 0) {
        buffer[length++] = digits[value & 0xF];
        value >>= 4;
    }
    while (length > 0) {
        putchar(buffer[--length]);
    }
}

int read_line(char *buffer, size_t capacity) {
    size_t length = 0;

    for (;;) {
        char character;
        long result = sys_read(0, &character, 1);
        if (result <= 0) {
            return -1;
        }

        if (character == '\r') {
            continue;
        }
        if (character == '\n') {
            buffer[length] = '\0';
            putchar('\n');
            return (int)length;
        }
        if (character == '\b' || character == 127) {
            if (length > 0) {
                length--;
                sys_write(1, "\b \b", 3);
            }
            continue;
        }
        if (character >= 32 && character < 127 && length + 1 < capacity) {
            buffer[length++] = character;
            putchar(character);
        }
    }
}
