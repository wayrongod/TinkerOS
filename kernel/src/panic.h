#ifndef TINKEROS_PANIC_H
#define TINKEROS_PANIC_H

#include <stdnoreturn.h>

noreturn void hcf(void);
noreturn void panic(const char *message);

#endif
