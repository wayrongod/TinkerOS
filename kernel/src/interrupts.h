#ifndef TINKEROS_INTERRUPTS_H
#define TINKEROS_INTERRUPTS_H

#include <stdint.h>

struct interrupt_frame {
    uint64_t r15, r14, r13, r12, r11, r10, r9, r8;
    uint64_t rbp, rdi, rsi, rdx, rcx, rbx, rax;
    uint64_t vector, error;
    uint64_t rip, cs, rflags, rsp, ss;
};

struct interrupt_frame *interrupt_dispatch(struct interrupt_frame *frame);
void interrupts_init(void);
void interrupts_enable(void);
void interrupts_disable(void);

#endif
