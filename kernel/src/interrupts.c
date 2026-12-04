#include "interrupts.h"

#include <stddef.h>
#include <stdint.h>

#include "console.h"
#include "io.h"
#include "keyboard.h"
#include "panic.h"
#include "scheduler.h"
#include "vmm.h"
#include "string.h"
#include "timer.h"

struct idt_entry {
    uint16_t offset_low;
    uint16_t selector;
    uint8_t ist;
    uint8_t type_attr;
    uint16_t offset_mid;
    uint32_t offset_high;
    uint32_t zero;
} __attribute__((packed));

struct idt_pointer {
    uint16_t limit;
    uint64_t base;
} __attribute__((packed));

extern uint64_t isr_stub_table[48];
extern void isr_unknown(void);

void idt_load(const struct idt_pointer *pointer);

static struct idt_entry idt[256];
static struct idt_pointer idt_pointer;

static const char *const exception_names[32] = {
    "divide error",
    "debug",
    "non-maskable interrupt",
    "breakpoint",
    "overflow",
    "bound range exceeded",
    "invalid opcode",
    "device not available",
    "double fault",
    "coprocessor segment overrun",
    "invalid TSS",
    "segment not present",
    "stack-segment fault",
    "general protection fault",
    "page fault",
    "reserved exception",
    "x87 floating-point exception",
    "alignment check",
    "machine check",
    "SIMD floating-point exception",
    "virtualization exception",
    "control protection exception",
    "reserved exception",
    "reserved exception",
    "reserved exception",
    "reserved exception",
    "reserved exception",
    "reserved exception",
    "hypervisor injection exception",
    "VMM communication exception",
    "security exception",
    "reserved exception",
};

static uint64_t read_cr2(void) {
    uint64_t value;
    __asm__ volatile("mov %%cr2, %0" : "=r"(value));
    return value;
}

static void idt_set(uint8_t vector, uint64_t handler) {
    idt[vector].offset_low = (uint16_t)(handler & 0xffffu);
    idt[vector].selector = 0x08;
    idt[vector].ist = 0;
    idt[vector].type_attr = 0x8e; 
    idt[vector].offset_mid = (uint16_t)((handler >> 16) & 0xffffu);
    idt[vector].offset_high = (uint32_t)((handler >> 32) & 0xffffffffu);
    idt[vector].zero = 0;
}

static void pic_remap(void) {
    
    outb(0x20, 0x11);
    io_wait();
    outb(0xa0, 0x11);
    io_wait();

    
    outb(0x21, 0x20);
    io_wait();
    outb(0xa1, 0x28);
    io_wait();

    
    outb(0x21, 0x04);
    io_wait();
    outb(0xa1, 0x02);
    io_wait();

    
    outb(0x21, 0x01);
    io_wait();
    outb(0xa1, 0x01);
    io_wait();

    
    outb(0x21, 0xff);
    outb(0xa1, 0xff);
}

static void pic_eoi(uint64_t irq) {
    if (irq >= 8) {
        outb(0xa0, 0x20);
    }
    outb(0x20, 0x20);
}

static void dump_exception(const struct interrupt_frame *frame) {
    uint64_t vector = frame->vector & 0xffu;
    const char *name = vector < 32 ? exception_names[vector] : "unknown";

    kprintf("\n*** CPU EXCEPTION %lu: %s ***\n",
            (unsigned long)vector, name);
    kprintf("error: 0x%lx\n", (unsigned long)frame->error);

    if (vector == 14) {
        kprintf("CR2:   0x%lx\n", (unsigned long)read_cr2());
    }

    kprintf("RIP:   0x%lx  CS: 0x%lx  RFLAGS: 0x%lx\n",
            (unsigned long)frame->rip,
            (unsigned long)frame->cs,
            (unsigned long)frame->rflags);
    kprintf("RSP:   0x%lx  SS: 0x%lx\n",
            (unsigned long)frame->rsp,
            (unsigned long)frame->ss);

    kprintf("RAX: 0x%lx  RBX: 0x%lx  RCX: 0x%lx  RDX: 0x%lx\n",
            (unsigned long)frame->rax, (unsigned long)frame->rbx,
            (unsigned long)frame->rcx, (unsigned long)frame->rdx);
    kprintf("RSI: 0x%lx  RDI: 0x%lx  RBP: 0x%lx\n",
            (unsigned long)frame->rsi, (unsigned long)frame->rdi,
            (unsigned long)frame->rbp);
    kprintf("R8:  0x%lx  R9:  0x%lx  R10: 0x%lx  R11: 0x%lx\n",
            (unsigned long)frame->r8, (unsigned long)frame->r9,
            (unsigned long)frame->r10, (unsigned long)frame->r11);
    kprintf("R12: 0x%lx  R13: 0x%lx  R14: 0x%lx  R15: 0x%lx\n",
            (unsigned long)frame->r12, (unsigned long)frame->r13,
            (unsigned long)frame->r14, (unsigned long)frame->r15);

    hcf();
}

struct interrupt_frame *interrupt_dispatch(struct interrupt_frame *frame) {
    if (frame->vector == 14) {
        if ((frame->error & 0x2) != 0
         && vmm_handle_cow_fault(scheduler_current(), read_cr2())) {
            return frame;
        }
        dump_exception(frame);
        return frame;
    }

    if (frame->vector < 32) {
        dump_exception(frame);
        return frame;
    }

    if (frame->vector == 0xff) {
        return scheduler_schedule(frame);
    }

    if (frame->vector < 48) {
        uint64_t irq = frame->vector - 32;

        if (irq == 0) {
            timer_on_irq();
            pic_eoi(irq);
            return scheduler_schedule(frame);
        }
        if (irq == 1) {
            keyboard_on_irq();
        }

        pic_eoi(irq);
        return frame;
    }

    kprintf("spurious interrupt %lu\n", (unsigned long)frame->vector);
    return frame;
}

void interrupts_init(void) {
    memset(idt, 0, sizeof(idt));

    for (uint8_t vector = 0; vector < 48; vector++) {
        idt_set(vector, isr_stub_table[vector]);
    }
    for (unsigned int vector = 48; vector < 256; vector++) {
        idt_set((uint8_t)vector, (uint64_t)(uintptr_t)isr_unknown);
    }

    idt_pointer.limit = (uint16_t)(sizeof(idt) - 1);
    idt_pointer.base = (uint64_t)(uintptr_t)&idt;
    idt_load(&idt_pointer);

    pic_remap();
    timer_init();
    keyboard_init();

    
    outb(0x21, 0xf8);
    outb(0xa1, 0xff);
}

void interrupts_enable(void) {
    __asm__ volatile("sti" : : : "memory");
}

void interrupts_disable(void) {
    __asm__ volatile("cli" : : : "memory");
}
