#include "libc.h"

void _start(void) {
    puts("Hello from ELF!");
    sys_exit(0);
}
