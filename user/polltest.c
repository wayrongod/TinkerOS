#include "libc.h"

int main(int argc, char **argv) {
    (void)argc;
    (void)argv;

    int fds[2];
    if (sys_pipe(fds) < 0) {
        puts("polltest: pipe failed");
        return 1;
    }

    struct pollfd pfd;
    pfd.fd = fds[0];
    pfd.events = POLLIN;
    pfd.revents = 0;

    long ready = sys_poll(&pfd, 1, 0);
    if (ready != 0) {
        puts("polltest: poll nonblocking on empty pipe failed");
        return 1;
    }
    puts("polltest: poll nonblocking empty OK");

    long pid = sys_fork();
    if (pid < 0) {
        puts("polltest: fork failed");
        return 1;
    }
    if (pid == 0) {
        sys_close(fds[0]);
        const char *message = "poll";
        sys_write(fds[1], message, 4);
        sys_close(fds[1]);
        sys_exit(0);
    }

    sys_close(fds[1]);

    ready = sys_poll(&pfd, 1, -1);
    if (ready < 1 || (pfd.revents & POLLIN) == 0) {
        puts("polltest: poll POLLIN failed");
        return 1;
    }
    puts("polltest: poll POLLIN OK");

    char buffer[4];
    long count = sys_read(fds[0], buffer, sizeof(buffer));
    if (count != 4) {
        puts("polltest: read after poll failed");
        return 1;
    }

    int status = -1;
    sys_waitpid((int)pid, &status, 0);

    pfd.events = POLLIN;
    pfd.revents = 0;
    ready = sys_poll(&pfd, 1, 0);
    if ((pfd.revents & (POLLIN | POLLHUP)) == 0) {
        puts("polltest: poll POLLHUP failed");
        return 1;
    }

    struct tinker_fd_set readfds;
    for (size_t i = 0; i < sizeof(readfds) / sizeof(uint64_t); i++) {
        readfds.bits[i] = 0;
    }
    readfds.bits[fds[0] / 64] |= (1ULL << (fds[0] % 64));
    struct tinker_timeval tv;
    tv.tv_sec = 0;
    tv.tv_usec = 0;
    int sready = sys_select(fds[0] + 1, &readfds, NULL, NULL, &tv);
    if (sready < 0) {
        puts("polltest: select failed");
        return 1;
    }
    puts("polltest: select OK");

    sys_close(fds[0]);
    puts("polltest: OK");
    return 0;
}
