#include "libc.h"

static volatile int got_signal;

static void out(const char *text) {
    sys_write(1, text, strlen(text));
}

static void on_sigint(int sig) {
    got_signal = sig;
}

// Delivery happens on a user-mode timer tick. Wait for the handler, not
// a fixed number of instructions. The QEMU harness bounds the whole test.
static void await_termination(int sig) {
    if (sys_kill((int)sys_getpid(), sig) < 0) {
        sys_exit(1);
    }
    for (;;) {
        __asm__ volatile ("pause");
    }
}

int main(int argc, char **argv) {
    (void)argc;
    (void)argv;

    if (sys_signal(SIGINT, on_sigint) < 0 ||
        sys_kill((int)sys_getpid(), SIGINT) < 0) {
        puts("sigtest: SIGINT setup failed");
        return 1;
    }
    while (!got_signal) {
        __asm__ volatile ("pause");
    }

    if (got_signal != SIGINT) {
        puts("sigtest: SIGINT handler not called");
        return 1;
    }
    puts("sigtest: SIGINT handler called and restored");

    long child = sys_fork();
    if (child < 0) return 1;
    if (child == 0) {
        await_termination(SIGTERM);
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
    if (child2 < 0) return 1;
    if (child2 == 0) {
        await_termination(SIGKILL);
    }

    int status2 = -1;
    if (sys_waitpid((int)child2, &status2, 0) < 0) return 1;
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

