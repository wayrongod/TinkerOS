#include "gdt.h"

#include <stddef.h>
#include <stdint.h>

#include "string.h"

struct gdt_pointer {
    uint16_t limit;
    uint64_t base;
} __attribute__((packed));

/*
 * 64-bit Task State Segment. We do not use hardware task switching, but
 * ring 3 needs TSS.rsp0 and IST gives us safe stacks for double faults.
 */
struct tss {
    uint32_t reserved0;
    uint64_t rsp0;
    uint64_t rsp1;
    uint64_t rsp2;
    uint64_t reserved1;
    uint64_t ist[7];
    uint64_t reserved2;
    uint16_t reserved3;
    uint16_t iomap_base;
} __attribute__((packed));

static uint64_t gdt[5];
static struct gdt_pointer gdt_pointer;
static struct tss tss;

void gdt_load(const struct gdt_pointer *pointer);

static uint64_t make_code_descriptor(void) {
    /* base = 0, limit = 0xfffff, access = 0x9a, flags = 0xa (long mode). */
    return 0x00af9a000000ffffULL;
}

static uint64_t make_data_descriptor(void) {
    /* base = 0, limit = 0xfffff, access = 0x92, flags = 0xc (4 KiB gran). */
    return 0x00cf92000000ffffULL;
}

static void set_tss_descriptor(uint64_t index, uint64_t base, uint32_t limit) {
    /* 16-byte system descriptor split over two 8-byte GDT slots. */
    gdt[index] = (uint64_t)(limit & 0xffffu)
               | ((base & 0xffffffu) << 16)
               | ((uint64_t)0x89u << 40)
               | ((uint64_t)((limit >> 16) & 0xfu) << 48)
               | (((base >> 24) & 0xffu) << 56);
    gdt[index + 1] = base >> 32;
}

void gdt_init(void) {
    memset(&tss, 0, sizeof(tss));
    tss.iomap_base = (uint16_t)sizeof(tss);

    gdt[0] = 0;
    gdt[1] = make_code_descriptor();
    gdt[2] = make_data_descriptor();
    set_tss_descriptor(3, (uint64_t)(uintptr_t)&tss, sizeof(tss) - 1);

    gdt_pointer.limit = (uint16_t)(sizeof(gdt) - 1);
    gdt_pointer.base = (uint64_t)(uintptr_t)&gdt;

    gdt_load(&gdt_pointer);
}

void gdt_set_kernel_stack(uint64_t stack_top) {
    tss.rsp0 = stack_top;
}
