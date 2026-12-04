#include "libc.h"

static int shared;
static char buffer[4096];

int main(int argc, char **argv) {
    (void)argc;
    (void)argv;

    shared = 1;
    buffer[0] = 'A';
    buffer[sizeof(buffer) - 1] = 'Z';

    long pid = sys_fork();
    if (pid < 0) {
        puts("cowtest: fork failed");
        return 1;
    }

    if (pid == 0) {
        shared = 2;
        buffer[0] = 'B';
        buffer[sizeof(buffer) - 1] = 'Y';
        if (shared != 2 || buffer[0] != 'B' || buffer[sizeof(buffer) - 1] != 'Y') {
            puts("cowtest: child write failed");
            sys_exit(1);
        }
        puts("cowtest: child modified its private copy");
        sys_exit(0);
    }

    int status = -1;
    if (sys_waitpid((int)pid, &status, 0) < 0) {
        puts("cowtest: waitpid failed");
        return 1;
    }

    if (status != 0) {
        puts("cowtest: child failed");
        return 1;
    }

    if (shared != 1 || buffer[0] != 'A' || buffer[sizeof(buffer) - 1] != 'Z') {
        puts("cowtest: parent isolation FAILED");
        return 1;
    }

    shared = 3;
    if (shared != 3) {
        puts("cowtest: parent write FAILED");
        return 1;
    }

    puts("cowtest: parent isolated, parent write OK");
    return 0;
}
