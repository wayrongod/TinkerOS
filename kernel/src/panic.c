#include "panic.h"

#include "console.h"

noreturn void hcf(void) {
    for (;;) {
        __asm__ volatile("cli; hlt" : : : "memory");
    }
}

noreturn void panic(const char *message) {
    kprintf("\n*** KERNEL PANIC ***\n");
    kprintf("%s\n", message);
    kprintf("System halted.\n");
    hcf();
}
