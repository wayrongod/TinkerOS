#include "serial.h"
#include "io.h"

#define COM1 0x3F8

void serial_init(void) {
    
    outb(COM1 + 1, 0x00);
    outb(COM1 + 3, 0x80);
    outb(COM1 + 0, 0x03);
    outb(COM1 + 1, 0x00);
    outb(COM1 + 3, 0x03);
    outb(COM1 + 2, 0xC7);
    outb(COM1 + 4, 0x0B);
}

static int serial_transmit_ready(void) {
    return (inb(COM1 + 5) & 0x20) != 0;
}

void serial_putc(char character) {
    if (character == '\n') {
        serial_putc('\r');
    }

    
    for (unsigned int spins = 0; spins < 100000; spins++) {
        if (serial_transmit_ready()) {
            outb(COM1, (uint8_t)character);
            return;
        }
    }
}

void serial_write(const char *string) {
    while (*string != '\0') {
        serial_putc(*string++);
    }
}

int serial_pending(void) {
    return (inb(COM1 + 5) & 0x01) != 0;
}

int serial_trygetc(void) {
    if ((inb(COM1 + 5) & 0x01) == 0) {
        return -1;
    }
    // A terminal sends CR for Enter. A script usually sends LF or CRLF.
    static int after_cr;
    int ch = inb(COM1);
    int skip_lf = after_cr && ch == '\n';
    after_cr = ch == '\r';
    if (skip_lf) return -1;
    return after_cr ? '\n' : ch;
}
