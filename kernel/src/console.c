#include "console.h"

#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "fb.h"
#include "serial.h"

void console_init(const struct boot_info *info) {
    serial_init();
    fb_init(info);
}

void console_putc(char character) {
    serial_putc(character);
    fb_putc(character);
}

void console_write(const char *string) {
    while (*string != '\0') {
        console_putc(*string++);
    }
}

void console_clear(void) {
    serial_write("\033[2J\033[H");
    fb_clear();
}

static void print_unsigned(uint64_t value, unsigned int base, bool uppercase) {
    const char *digits = uppercase
        ? "0123456789ABCDEF"
        : "0123456789abcdef";
    char buffer[64];
    size_t length = 0;

    if (value == 0) {
        buffer[length++] = '0';
    }

    while (value != 0) {
        buffer[length++] = digits[value % base];
        value /= base;
    }

    while (length > 0) {
        console_putc(buffer[--length]);
    }
}

static void print_signed(int64_t value) {
    uint64_t magnitude;

    if (value < 0) {
        console_putc('-');
        /* Negating INT64_MIN is undefined, so do it without overflowing. */
        magnitude = (uint64_t)(-(value + 1)) + 1;
    } else {
        magnitude = (uint64_t)value;
    }

    print_unsigned(magnitude, 10, false);
}

void kprintf(const char *format, ...) {
    va_list arguments;
    va_start(arguments, format);

    while (*format != '\0') {
        if (*format != '%') {
            console_putc(*format++);
            continue;
        }

        format++;

        bool is_long = false;
        bool is_size = false;

        while (*format == 'l' || *format == 'z') {
            if (*format == 'l') {
                is_long = true;
            } else {
                is_size = true;
            }
            format++;
        }

        switch (*format) {
            case '%':
                console_putc('%');
                break;

            case 'c':
                console_putc((char)va_arg(arguments, int));
                break;

            case 's': {
                const char *string = va_arg(arguments, const char *);
                console_write(string != NULL ? string : "(null)");
                break;
            }

            case 'd':
            case 'i': {
                int64_t value;
                if (is_long) {
                    value = va_arg(arguments, long);
                } else if (is_size) {
                    value = (int64_t)va_arg(arguments, size_t);
                } else {
                    value = va_arg(arguments, int);
                }
                print_signed(value);
                break;
            }

            case 'u':
            case 'x':
            case 'X': {
                uint64_t value;
                if (is_long) {
                    value = va_arg(arguments, unsigned long);
                } else if (is_size) {
                    value = va_arg(arguments, size_t);
                } else {
                    value = va_arg(arguments, unsigned int);
                }

                if (*format == 'u') {
                    print_unsigned(value, 10, false);
                } else {
                    print_unsigned(value, 16, *format == 'X');
                }
                break;
            }

            case 'p': {
                uintptr_t pointer = (uintptr_t)va_arg(arguments, void *);
                console_write("0x");
                print_unsigned(pointer, 16, false);
                break;
            }

            case '\0':
                format--;
                break;

            default:
                console_putc('%');
                console_putc(*format);
                break;
        }

        if (*format != '\0') {
            format++;
        }
    }

    va_end(arguments);
}
