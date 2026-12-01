#include <stddef.h>
#include <stdint.h>

#include "console.h"
#include "gdt.h"
#include "heap.h"
#include "panic.h"
#include "scheduler.h"
#include "syscall.h"

extern void syscall_entry(void);

uint64_t syscall_kernel_rsp;
uint64_t syscall_user_rsp;
uint64_t syscall_saved_rip;
uint64_t syscall_saved_num;

static void wrmsr(uint32_t msr, uint64_t value) {
    uint32_t low = (uint32_t)(value & 0xFFFFFFFFULL);
    uint32_t high = (uint32_t)(value >> 32);
    __asm__ volatile("wrmsr" :: "c"(msr), "a"(low), "d"(high) : "memory");
}

static uint64_t rdmsr(uint32_t msr) {
    uint32_t low, high;
    __asm__ volatile("rdmsr" : "=a"(low), "=d"(high) : "c"(msr));
    return ((uint64_t)high << 32) | low;
}

void syscall_init(void) {
    
    uint64_t cr4;
    __asm__ volatile("mov %%cr4, %0" : "=r"(cr4));
    cr4 &= ~(1ULL << 21);
    __asm__ volatile("mov %0, %%cr4" :: "r"(cr4) : "memory");

    
    uint64_t efer = rdmsr(0xC0000080ULL);
    efer |= 1ULL; 
    wrmsr(0xC0000080ULL, efer);

    
    uint64_t star = ((uint64_t)0x20ULL << 48) |
                    ((uint64_t)GDT_KERNEL_CODE << 32);
    wrmsr(0xC0000081ULL, star);

    
    wrmsr(0xC0000082ULL, (uint64_t)(uintptr_t)syscall_entry);

    
    wrmsr(0xC0000084ULL, 0x200ULL);
}

uint64_t syscall_dispatch(uint64_t number, uint64_t arg1, uint64_t arg2,
                          uint64_t arg3, uint64_t arg4, uint64_t arg5) {
    (void)arg4;
    (void)arg5;

    switch (number) {
        case SYS_WRITE: {
            
            if (arg1 == 1 || arg1 == 2) {
                const char *buffer = (const char *)arg2;
                for (uint64_t i = 0; i < arg3; i++) {
                    console_putc(buffer[i]);
                }
            }
            return arg3;
        }
        case SYS_EXIT: {
            kprintf("\n[user exited with code %lu]\n", (unsigned long)arg1);
            scheduler_request_exit(arg1);
            return 1;
        }
        default:
            return (uint64_t)-1;
    }
}
