#include "calendar.h"

static unsigned month_days(unsigned year, unsigned month) {
    static const unsigned days[] = {31,28,31,30,31,30,31,31,30,31,30,31};
    bool leap = year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
    return days[month - 1] + (month == 2 && leap);
}

static void pair(char *dst, unsigned value) {
    dst[0] = '0' + value / 10;
    dst[1] = '0' + value % 10;
}

// Keep firmware wall time separate from monotonic uptime. No timezone guess.
bool calendar_format(struct boot_clock t, uint64_t elapsed, char text[20]) {
    if (t.year < 1900 || t.year > 9999 || !t.month || t.month > 12 ||
        !t.day || t.day > month_days(t.year, t.month) ||
        t.hour > 23 || t.minute > 59 || t.second > 59) return false;

    unsigned seconds = t.hour * 3600 + t.minute * 60 + t.second + elapsed % 86400;
    uint64_t days = elapsed / 86400 + seconds / 86400 + t.day - 1;
    while (days >= month_days(t.year, t.month)) {
        days -= month_days(t.year, t.month);
        if (++t.month > 12) {
            t.month = 1;
            if (++t.year > 9999) return false;
        }
    }

    pair(text, t.year / 100);
    pair(text + 2, t.year % 100);
    text[4] = text[7] = '-';
    pair(text + 5, t.month);
    pair(text + 8, days + 1);
    text[10] = ' ';
    pair(text + 11, seconds / 3600 % 24);
    text[13] = text[16] = ':';
    pair(text + 14, seconds / 60 % 60);
    pair(text + 17, seconds % 60);
    text[19] = 0;
    return true;
}
