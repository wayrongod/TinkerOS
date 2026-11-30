#include "keyboard.h"

#include <stdbool.h>
#include <stdint.h>

#include "io.h"

#define KEYBOARD_BUFFER_SIZE 256

static uint8_t buffer[KEYBOARD_BUFFER_SIZE];
static unsigned int head;
static unsigned int tail;
static bool shift;
static bool caps;
static bool extended;

/*
 * Scancode set 1. Index is the make code without the release bit.
 * Letters are lowercase here; the shift map provides uppercase.
 */
static const char keymap[128] = {
    [0x02] = '1', [0x03] = '2', [0x04] = '3', [0x05] = '4',
    [0x06] = '5', [0x07] = '6', [0x08] = '7', [0x09] = '8',
    [0x0a] = '9', [0x0b] = '0', [0x0c] = '-', [0x0d] = '=',
    [0x0e] = '\b', [0x0f] = '\t',
    [0x10] = 'q', [0x11] = 'w', [0x12] = 'e', [0x13] = 'r',
    [0x14] = 't', [0x15] = 'y', [0x16] = 'u', [0x17] = 'i',
    [0x18] = 'o', [0x19] = 'p', [0x1a] = '[', [0x1b] = ']',
    [0x1c] = '\n',
    [0x1e] = 'a', [0x1f] = 's', [0x20] = 'd', [0x21] = 'f',
    [0x22] = 'g', [0x23] = 'h', [0x24] = 'j', [0x25] = 'k',
    [0x26] = 'l', [0x27] = ';', [0x28] = '\'', [0x29] = '`',
    [0x2b] = '\\',
    [0x2c] = 'z', [0x2d] = 'x', [0x2e] = 'c', [0x2f] = 'v',
    [0x30] = 'b', [0x31] = 'n', [0x32] = 'm', [0x33] = ',',
    [0x34] = '.', [0x35] = '/',
    [0x39] = ' ',
};

static const char shiftmap[128] = {
    [0x02] = '!', [0x03] = '@', [0x04] = '#', [0x05] = '$',
    [0x06] = '%', [0x07] = '^', [0x08] = '&', [0x09] = '*',
    [0x0a] = '(', [0x0b] = ')', [0x0c] = '_', [0x0d] = '+',
    [0x0e] = '\b', [0x0f] = '\t',
    [0x10] = 'Q', [0x11] = 'W', [0x12] = 'E', [0x13] = 'R',
    [0x14] = 'T', [0x15] = 'Y', [0x16] = 'U', [0x17] = 'I',
    [0x18] = 'O', [0x19] = 'P', [0x1a] = '{', [0x1b] = '}',
    [0x1c] = '\n',
    [0x1e] = 'A', [0x1f] = 'S', [0x20] = 'D', [0x21] = 'F',
    [0x22] = 'G', [0x23] = 'H', [0x24] = 'J', [0x25] = 'K',
    [0x26] = 'L', [0x27] = ':', [0x28] = '"', [0x29] = '~',
    [0x2b] = '|',
    [0x2c] = 'Z', [0x2d] = 'X', [0x2e] = 'C', [0x2f] = 'V',
    [0x30] = 'B', [0x31] = 'N', [0x32] = 'M', [0x33] = '<',
    [0x34] = '>', [0x35] = '?',
    [0x39] = ' ',
};

static bool is_letter(char c) {
    return c >= 'a' && c <= 'z';
}

static void push(char character) {
    unsigned int next = (head + 1) % KEYBOARD_BUFFER_SIZE;
    if (next == tail) {
        return;
    }
    buffer[head] = (uint8_t)character;
    head = next;
}

static void handle_make(uint8_t code) {
    switch (code) {
        case 0x2a:
        case 0x36:
            shift = true;
            return;

        case 0x3a:
            caps = !caps;
            return;

        case 0x1d: /* left ctrl */
        case 0x38: /* left alt */
            return;

        default:
            break;
    }

    char character = shift ? shiftmap[code] : keymap[code];
    if (character == 0) {
        return;
    }

    if (is_letter(character) && caps) {
        character = (char)(character ^ 0x20);
    }

    push(character);
}

static int wait_input_clear(void) {
    for (unsigned int i = 0; i < 100000; i++) {
        if ((inb(0x64) & 0x02) == 0) {
            return 0;
        }
    }
    return -1;
}

static int wait_output_full(void) {
    for (unsigned int i = 0; i < 100000; i++) {
        if ((inb(0x64) & 0x01) != 0) {
            return 0;
        }
    }
    return -1;
}

void keyboard_init(void) {
    /* Throw away anything the firmware left in the output buffer. */
    while ((inb(0x64) & 0x01) != 0) {
        (void)inb(0x60);
    }

    /* Enable the first PS/2 port. */
    if (wait_input_clear() == 0) {
        outb(0x64, 0xae);
    }

    /* Enable keyboard IRQ1 and set-2 to set-1 translation in the 8042. */
    if (wait_input_clear() == 0) {
        outb(0x64, 0x20);
    }

    if (wait_output_full() == 0) {
        uint8_t config = inb(0x60);
        config |= 0x01;  /* keyboard interrupt */
        config &= (uint8_t)~0x10; /* keyboard clock enabled */
        config |= 0x40;  /* translate scancode set 2 into set 1 */

        if (wait_input_clear() == 0) {
            outb(0x64, 0x60);
        }
        if (wait_input_clear() == 0) {
            outb(0x60, config);
        }
    }
}

static void handle_break(uint8_t code) {
    switch (code) {
        case 0x2a:
        case 0x36:
            shift = false;
            break;

        default:
            break;
    }
}

void keyboard_on_irq(void) {
    uint8_t scancode = inb(0x60);

    if (scancode == 0xe0) {
        extended = true;
        return;
    }

    if (extended) {
        if ((scancode & 0x80) == 0) {
            /* Keypad enter and slash are the only extended keys we use. */
            if (scancode == 0x1c) {
                push('\n');
            } else if (scancode == 0x35) {
                push('/');
            }
        }
        extended = false;
        return;
    }

    uint8_t code = scancode & 0x7f;
    if ((scancode & 0x80) != 0) {
        handle_break(code);
    } else {
        handle_make(code);
    }
}

int keyboard_getchar(void) {
    if (head == tail) {
        return -1;
    }

    int character = buffer[tail];
    tail = (tail + 1) % KEYBOARD_BUFFER_SIZE;
    return character;
}
