#include "fb.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "font8x8_basic.h"
#include "string.h"

#define FONT_WIDTH   8
#define FONT_HEIGHT  8
#define FONT_SCALE   2
#define CELL_WIDTH   (FONT_WIDTH * FONT_SCALE)
#define CELL_HEIGHT  (FONT_HEIGHT * FONT_SCALE)

static struct boot_framebuffer framebuffer;
static uint32_t foreground;
static uint32_t background;
static size_t columns;
static size_t rows;
static size_t cursor_x;
static size_t cursor_y;
static bool ready;

static uint32_t channel_to_pixel(uint8_t value, uint8_t mask_size, uint8_t mask_shift) {
    if (mask_size == 0) {
        return 0;
    }

    uint64_t maximum = ((uint64_t)1 << mask_size) - 1;
    return (uint32_t)(((uint64_t)value * maximum / 255u) << mask_shift);
}

static uint32_t make_pixel(uint8_t red, uint8_t green, uint8_t blue) {
    return channel_to_pixel(red, framebuffer.red_mask_size, framebuffer.red_mask_shift)
         | channel_to_pixel(green, framebuffer.green_mask_size, framebuffer.green_mask_shift)
         | channel_to_pixel(blue, framebuffer.blue_mask_size, framebuffer.blue_mask_shift);
}

static void put_pixel(size_t x, size_t y, uint32_t colour) {
    uint8_t *base = (uint8_t *)(uintptr_t)framebuffer.address;
    uint8_t *row = base + y * framebuffer.pitch;
    ((uint32_t *)row)[x] = colour;
}

static void fill_rows(size_t first_row, size_t row_count, uint32_t colour) {
    for (size_t y = first_row; y < first_row + row_count; y++) {
        uint8_t *base = (uint8_t *)(uintptr_t)framebuffer.address;
        uint32_t *row = (uint32_t *)(base + y * framebuffer.pitch);
        for (size_t x = 0; x < framebuffer.width; x++) {
            row[x] = colour;
        }
    }
}

static void scroll(void) {
    if (framebuffer.height <= CELL_HEIGHT) {
        fill_rows(0, framebuffer.height, background);
        return;
    }

    uint8_t *base = (uint8_t *)(uintptr_t)framebuffer.address;
    size_t moved_bytes = (framebuffer.height - CELL_HEIGHT) * framebuffer.pitch;
    memmove(base,
            base + CELL_HEIGHT * framebuffer.pitch,
            moved_bytes);
    fill_rows(framebuffer.height - CELL_HEIGHT, CELL_HEIGHT, background);
}

static void draw_cell(char character) {
    if ((unsigned char)character < 32 || (unsigned char)character > 127) {
        character = '?';
    }

    size_t glyph_x = cursor_x * CELL_WIDTH;
    size_t glyph_y = cursor_y * CELL_HEIGHT;

    for (size_t row = 0; row < FONT_HEIGHT; row++) {
        unsigned char bits = (unsigned char)font8x8_basic[(unsigned char)character][row];
        for (size_t column = 0; column < FONT_WIDTH; column++) {
            /* font8x8_basic stores the leftmost pixel in bit 0. */
            uint32_t colour = (bits & (1u << column)) ? foreground : background;
            for (size_t dy = 0; dy < FONT_SCALE; dy++) {
                for (size_t dx = 0; dx < FONT_SCALE; dx++) {
                    put_pixel(glyph_x + column * FONT_SCALE + dx,
                              glyph_y + row * FONT_SCALE + dy,
                              colour);
                }
            }
        }
    }
}

static void advance_cursor(void) {
    cursor_x++;
    if (cursor_x >= columns) {
        cursor_x = 0;
        cursor_y++;
    }

    if (cursor_y >= rows) {
        scroll();
        cursor_y = rows - 1;
    }
}

bool fb_init(const struct boot_info *info) {
    ready = false;

    if (info == NULL || !info->framebuffer_present) {
        return false;
    }

    framebuffer = info->framebuffer;

    if (framebuffer.address == 0
     || framebuffer.bpp != 32
     || framebuffer.width == 0
     || framebuffer.height == 0
     || framebuffer.pitch < framebuffer.width * 4) {
        return false;
    }

    columns = framebuffer.width / CELL_WIDTH;
    rows = framebuffer.height / CELL_HEIGHT;
    if (columns == 0 || rows == 0) {
        return false;
    }

    foreground = make_pixel(0xE6, 0xE6, 0xE6);
    background = make_pixel(0x10, 0x14, 0x20);
    cursor_x = 0;
    cursor_y = 0;
    ready = true;

    fill_rows(0, framebuffer.height, background);
    return true;
}

bool fb_ready(void) {
    return ready;
}

void fb_clear(void) {
    if (!ready) {
        return;
    }

    fill_rows(0, framebuffer.height, background);
    cursor_x = 0;
    cursor_y = 0;
}

void fb_putc(char character) {
    if (!ready) {
        return;
    }

    switch (character) {
        case '\n':
            cursor_x = 0;
            cursor_y++;
            if (cursor_y >= rows) {
                scroll();
                cursor_y = rows - 1;
            }
            break;

        case '\r':
            cursor_x = 0;
            break;

        case '\t':
            for (int i = 0; i < 4; i++) {
                fb_putc(' ');
            }
            break;

        case '\b':
            if (cursor_x > 0) {
                cursor_x--;
                draw_cell(' ');
            } else if (cursor_y > 0) {
                cursor_y--;
                cursor_x = columns - 1;
                draw_cell(' ');
            }
            break;

        default:
            draw_cell(character);
            advance_cursor();
            break;
    }
}

void fb_write(const char *string) {
    while (*string != '\0') {
        fb_putc(*string++);
    }
}

size_t fb_width(void) {
    return ready ? framebuffer.width : 0;
}

size_t fb_height(void) {
    return ready ? framebuffer.height : 0;
}
