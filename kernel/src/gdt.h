#ifndef TINKEROS_GDT_H
#define TINKEROS_GDT_H

#include <stdint.h>

#define GDT_KERNEL_CODE 0x08
#define GDT_KERNEL_DATA 0x10
#define GDT_TSS         0x18
#define GDT_USER_DATA   0x28
#define GDT_USER_CODE   0x30
#define GDT_USER_DATA_RPL3 (GDT_USER_DATA | 3)
#define GDT_USER_CODE_RPL3 (GDT_USER_CODE | 3)

void gdt_init(void);
void gdt_set_kernel_stack(uint64_t stack_top);

#endif
