#include <stdint.h>

#include "console.h"
#include "panic.h"

/*
 * Stack canary used by -fstack-protector-strong. A fixed non-zero value is
 * enough to catch the common case of a linear stack overflow clobbering the
 * saved frame; it is not a substitute for ASLR or a real RNG, which arrive
 * with the user-space and entropy milestones.
 */
uintptr_t __stack_chk_guard = 0x595e9fbd94fda766ULL;

void __stack_chk_fail(void) {
    panic("stack smashing detected (__stack_chk_fail)");
}
