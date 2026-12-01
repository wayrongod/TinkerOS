static void sys_write(int fd, const char *buf, unsigned long len) {
    __asm__ volatile("syscall" : : "a"(1), "D"(fd), "S"(buf), "d"(len) : "rcx", "r11", "memory");
}

static void sys_exit(int code) {
    __asm__ volatile("syscall" : : "a"(2), "D"(code) : "rcx", "r11", "memory");
}

void _start(void) {
    sys_write(1, "Hello from ELF!\n", 16);
    sys_exit(0);
}
