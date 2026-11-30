#ifndef TINKEROS_CONSOLE_H
#define TINKEROS_CONSOLE_H

#include "tinkeros/boot_info.h"

void console_init(const struct boot_info *info);
void console_putc(char character);
void console_write(const char *string);
void console_clear(void);
void kprintf(const char *format, ...) __attribute__((format(printf, 1, 2)));

#endif
