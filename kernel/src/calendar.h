#ifndef TINKEROS_CALENDAR_H
#define TINKEROS_CALENDAR_H

#include <stdbool.h>
#include "tinkeros/boot_info.h"

bool calendar_format(struct boot_clock start, uint64_t elapsed, char text[20]);

#endif
