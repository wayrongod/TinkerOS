#include <assert.h>
#include <string.h>
#include "calendar.h"

int main(void) {
    char text[20];
    struct boot_clock t = {2000, 2, 28, 23, 59, 59};
    assert(calendar_format(t, 1, text) && !strcmp(text, "2000-02-29 00:00:00"));
    assert(calendar_format(t, 86401, text) && !strcmp(text, "2000-03-01 00:00:00"));
    t.year = 2100;
    assert(calendar_format(t, 1, text) && !strcmp(text, "2100-03-01 00:00:00"));
    t.day = 29;
    assert(!calendar_format(t, 0, text));
    t.month = 12;
    t.day = 31;
    assert(calendar_format(t, 2, text) && !strcmp(text, "2101-01-01 00:00:01"));
    assert(!calendar_format(t, UINT64_MAX, text));
    assert(!calendar_format((struct boot_clock){0}, 0, text));
}
