#include <stdint.h>

#include "console.h"
#include "panic.h"


uintptr_t __stack_chk_guard = 0x595e9fbd94fda766ULL;

void __stack_chk_fail(void) {
    panic("stack smashing detected (__stack_chk_fail)");
}
