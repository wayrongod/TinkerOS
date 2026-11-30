#ifndef TINKEROS_FB_H
#define TINKEROS_FB_H

#include <stdbool.h>
#include <stddef.h>

#include "tinkeros/boot_info.h"

bool fb_init(const struct boot_info *info);
bool fb_ready(void);
void fb_clear(void);
void fb_putc(char character);
void fb_write(const char *string);
size_t fb_width(void);
size_t fb_height(void);

#endif
