#include "libc.h"

#define TOTAL 20000

int main(int argc, char **argv) {
    (void)argc;
    (void)argv;

    int fds[2];
    if (sys_pipe(fds) < 0) {
        puts("pipetest: pipe failed");
        return 1;
    }

    long pid = sys_fork();
    if (pid < 0) {
        puts("pipetest: fork failed");
        return 1;
    }

    if (pid == 0) {
        sys_close(fds[0]);
        unsigned char buffer[512];
        int sent = 0;
        while (sent < TOTAL) {
            int chunk = TOTAL - sent;
            if (chunk > 512) {
                chunk = 512;
            }
            for (int i = 0; i < chunk; i++) {
                buffer[i] = (unsigned char)((sent + i) & 0xFF);
            }
            long written = sys_write(fds[1], buffer, (size_t)chunk);
            if (written <= 0) {
                puts("pipetest: write failed");
                sys_exit(1);
            }
            sent += (int)written;
        }
        sys_close(fds[1]);
        sys_exit(0);
    }

    sys_close(fds[1]);

    int received = 0;
    int ok = 1;
    int status = 0;
    unsigned char buffer[512];
    for (;;) {
        long count = sys_read(fds[0], buffer, sizeof(buffer));
        if (count < 0) {
            ok = 0;
            break;
        }
        if (count == 0) {
            break;
        }
        for (long i = 0; i < count; i++) {
            if (buffer[i] != (unsigned char)((received + (int)i) & 0xFF)) {
                ok = 0;
            }
        }
        received += (int)count;
    }

    sys_close(fds[0]);
    if (sys_waitpid((int)pid, &status, 0) < 0) {
        ok = 0;
    }
    if (status != 0) {
        ok = 0;
    }
    if (received != TOTAL) {
        ok = 0;
    }

    if (!ok) {
        puts("pipetest: FAILED");
        return 1;
    }

    puts("pipetest: 20000 bytes OK");
    return 0;
}
