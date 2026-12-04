#include "libc.h"

static volatile int got_signal;

static void out(const char *text) {
    sys_write(1, text, strlen(text));
}

static void on_sigint(int sig) {
    got_signal = sig;
}

int main(int argc, char **argv) {
    (void)argc;
    (void)argv;

    sys_signal(SIGINT, on_sigint);
    int pid = (int)sys_getpid();
    got_signal = 0;
    sys_kill(pid, SIGINT);

    for (volatile long i = 0; i < 4000000; i++) {
    }

    if (got_signal != SIGINT) {
        puts("sigtest: SIGINT handler not called");
        return 1;
    }
    puts("sigtest: SIGINT handler called and restored");

    long child = sys_fork();
    if (child == 0) {
        sys_kill((int)sys_getpid(), SIGTERM);
        for (volatile long i = 0; i < 4000000; i++) {
        }
        sys_exit(0);
    }

    int status = -1;
    if (sys_waitpid((int)child, &status, 0) < 0) {
        puts("sigtest: waitpid failed");
        return 1;
    }

    if (status == 128 + SIGTERM) {
        puts("sigtest: SIGTERM default kill status 143");
    } else {
        out("sigtest: unexpected status ");
        print_uint((uint64_t)status);
        putchar('\n');
        return 1;
    }

    long child2 = sys_fork();
    if (child2 == 0) {
        sys_kill((int)sys_getpid(), SIGKILL);
        for (volatile long i = 0; i < 4000000; i++) {
        }
        sys_exit(0);
    }

    int status2 = -1;
    sys_waitpid((int)child2, &status2, 0);
    if (status2 == 128 + SIGKILL) {
        puts("sigtest: SIGKILL status 137");
    } else {
        out("sigtest: unexpected SIGKILL status ");
        print_uint((uint64_t)status2);
        putchar('\n');
        return 1;
    }

    puts("sigtest: OK");
    return 0;
}

