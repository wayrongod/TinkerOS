#include "libc.h"

int main(int argc, char **argv) {
    (void)argc;
    (void)argv;

    puts("forktest: start");
    long pid = sys_fork();
    if (pid < 0) {
        puts("forktest: fork failed");
        return 1;
    }

    if (pid == 0) {
        puts("forktest: child running");
        sys_exit(42);
    }

    print_uint((uint64_t)pid);
    puts(" forked");
    int status = -1;
    long waited = sys_waitpid((int)pid, &status, 0);
    if (waited != pid) {
        puts("forktest: waitpid failed");
        return 1;
    }
    if (status != 42) {
        puts("forktest: unexpected exit status");
        return 1;
    }
    puts("forktest: child exit status 42");
    return 0;
}
