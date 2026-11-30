#include "timer.h"

#include "io.h"

#define PIT_INPUT_HZ 1193182u

static volatile uint64_t ticks;

void timer_init(void) {
    uint32_t divisor = PIT_INPUT_HZ / TIMER_HZ;

    /* Channel 0, lobyte/hibyte, mode 3 (square wave). */
    outb(0x43, 0x36);
    outb(0x40, (uint8_t)(divisor & 0xffu));
    outb(0x40, (uint8_t)((divisor >> 8) & 0xffu));
}

void timer_on_irq(void) {
    ticks++;
}

uint64_t timer_ticks(void) {
    return ticks;
}

uint64_t timer_uptime_seconds(void) {
    return ticks / TIMER_HZ;
}
