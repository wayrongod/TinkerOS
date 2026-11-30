#ifndef TINKEROS_TIMER_H
#define TINKEROS_TIMER_H

#include <stdint.h>

#define TIMER_HZ 100u

void timer_init(void);
void timer_on_irq(void);
uint64_t timer_ticks(void);
uint64_t timer_uptime_seconds(void);

#endif
