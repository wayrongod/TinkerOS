#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "console.h"
#include "gdt.h"
#include "heap.h"
#include "pmm.h"
#include "syscall.h"
#include "user.h"
#include "tinkeros/boot_info.h"
#include "vmm.h"

#define USER_CODE_VA 0x0000000000400000ULL
#define USER_STACK_VA 0x0000000000500000ULL

static const uint8_t user_code[] = {
    
    0x48, 0xc7, 0xc0, 0x01, 0x00, 0x00, 0x00,
    
    0x48, 0xc7, 0xc7, 0x01, 0x00, 0x00, 0x00,
    
    0x48, 0xbe, 0x40, 0x00, 0x40, 0x00, 0x00, 0x00, 0x00, 0x00,
    
    0x48, 0xc7, 0xc2, 0x0d, 0x00, 0x00, 0x00,
    
    0x0f, 0x05,
    
    0x48, 0xc7, 0xc0, 0x02, 0x00, 0x00, 0x00,
    
    0x48, 0x31, 0xff,
    
    0x0f, 0x05,
    
};

static void fill_user_code(uint8_t *page) {
    memset(page, 0x90, PMM_PAGE_SIZE); 
    size_t code_len = sizeof(user_code);
    memcpy(page, user_code, code_len);
    
    const char *msg = "Hello user\n";
    size_t msg_len = 12;
    memcpy(page + 64, msg, msg_len);
}

void user_test(void) {
    
    void *kstack = kmalloc(8192);
    if (kstack == NULL) {
        kprintf("user_test: no memory for kernel stack\n");
        return;
    }
    syscall_kernel_rsp = (uint64_t)kstack + 8192;

    gdt_set_kernel_stack(syscall_kernel_rsp);

    
    uint64_t code_phys = pmm_alloc_page();
    if (code_phys == 0) {
        kprintf("user_test: no memory for user code\n");
        return;
    }
    uint8_t *code_page = (uint8_t *)(TINKEROS_HHDM_BASE + code_phys);
    fill_user_code(code_page);

    bool code_mapped = vmm_map_page(USER_CODE_VA, code_phys,
                                    VMM_FLAG_READ | VMM_FLAG_USER);
    kprintf("user_test: code map %s (phys 0x%lx)\n",
            code_mapped ? "ok" : "FAILED", (unsigned long)code_phys);

    
    uint64_t cr3;
    __asm__ volatile("mov %%cr3, %0" : "=r"(cr3));
    cr3 &= 0x000ffffffffff000ULL;

    
    __asm__ volatile("mov %0, %%cr3" :: "r"(cr3) : "memory");
    uint64_t *pml4 = (uint64_t *)(TINKEROS_HHDM_BASE + cr3);
    uint64_t *pdpt = (uint64_t *)(TINKEROS_HHDM_BASE + (pml4[(USER_CODE_VA>>39)&0x1FF] & 0x000ffffffffff000ULL));
    uint64_t *pd = (uint64_t *)(TINKEROS_HHDM_BASE + (pdpt[(USER_CODE_VA>>30)&0x1FF] & 0x000ffffffffff000ULL));
    uint64_t pd_entry = pd[(USER_CODE_VA >> 21) & 0x1FF];
    uint64_t *pt = (uint64_t *)(TINKEROS_HHDM_BASE + (pd_entry & 0x000ffffffffff000ULL));
    kprintf("user_test: PD entry = 0x%lx\n", (unsigned long)pd_entry);
    kprintf("user_test: PTE = 0x%lx\n", (unsigned long)pt[(USER_CODE_VA >> 12) & 0x1FF]);
    if (!code_mapped) {
        return;
    }
    
    
    vmm_map_page(USER_CODE_VA, code_phys, VMM_FLAG_READ | VMM_FLAG_USER);

    
    uint64_t stack_phys = pmm_alloc_page();
    if (stack_phys == 0) {
        kprintf("user_test: no memory for user stack\n");
        return;
    }
    if (!vmm_map_page(USER_STACK_VA, stack_phys,
                      VMM_FLAG_READ | VMM_FLAG_WRITE | VMM_FLAG_USER | VMM_FLAG_NX)) {
        kprintf("user_test: cannot map user stack\n");
        return;
    }

    uint64_t user_stack_top = USER_STACK_VA + PMM_PAGE_SIZE;

    kprintf("user_test: code:");
    for (int i = 0; i < 48; i++) {
        kprintf(" %x", code_page[i]);
    }
    kprintf("\n");
    kprintf("user_test: entering user mode at 0x%lx\n", (unsigned long)USER_CODE_VA);

    syscall_init();

    __asm__ volatile(
        "subq $40, %%rsp\n"
        "movq %4, 0(%%rsp)\n"   
        "movq %3, 8(%%rsp)\n"   
        "movq %2, 16(%%rsp)\n"  
        "movq %1, 24(%%rsp)\n"  
        "movq %0, 32(%%rsp)\n"  
        "iretq\n"
        :
        : "r"((uint64_t)GDT_USER_DATA_RPL3),
          "r"(user_stack_top),
          "r"(0x202ULL),
          "r"((uint64_t)GDT_USER_CODE_RPL3),
          "r"(USER_CODE_VA)
        : "memory"
    );

    
    kprintf("user_test: returned from user mode (unexpected)\n");
}