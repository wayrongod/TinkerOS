#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "console.h"
#include "elf.h"
#include "gdt.h"
#include "heap.h"
#include "pmm.h"
#include "syscall.h"
#include "tinkeros/boot_info.h"
#include "user.h"
#include "vfs.h"
#include "vmm.h"

#define ELF_MAGIC 0x464C457F
#define PT_LOAD 1
#define PF_X 1
#define PF_W 2
#define PF_R 4

typedef struct {
    unsigned char e_ident[16];
    uint16_t e_type;
    uint16_t e_machine;
    uint32_t e_version;
    uint64_t e_entry;
    uint64_t e_phoff;
    uint64_t e_shoff;
    uint32_t e_flags;
    uint16_t e_ehsize;
    uint16_t e_phentsize;
    uint16_t e_phnum;
    uint16_t e_shentsize;
    uint16_t e_shnum;
    uint16_t e_shstrndx;
} Elf64_Ehdr;

typedef struct {
    uint32_t p_type;
    uint32_t p_flags;
    uint64_t p_offset;
    uint64_t p_vaddr;
    uint64_t p_paddr;
    uint64_t p_filesz;
    uint64_t p_memsz;
    uint64_t p_align;
} Elf64_Phdr;

static uint64_t align_up_u64(uint64_t v, uint64_t a) {
    return (v + a - 1) & ~(a - 1);
}

static uint64_t align_down_u64(uint64_t v, uint64_t a) {
    return v & ~(a - 1);
}

void elf_run(const char *path) {
    
    uint64_t cr4;
    __asm__ volatile("mov %%cr4, %0" : "=r"(cr4));
    cr4 &= ~(1ULL << 21);
    __asm__ volatile("mov %0, %%cr4" :: "r"(cr4) : "memory");

    if (path == NULL) {
        kprintf("run: usage: run PATH\n");
        return;
    }

    void *data = NULL;
    uint64_t size = 0;
    if (!vfs_read_file(path, &data, &size)) {
        kprintf("run: cannot read %s\n", path);
        return;
    }

    if (size < sizeof(Elf64_Ehdr)) {
        kprintf("run: file too small\n");
        kfree(data);
        return;
    }

    Elf64_Ehdr *ehdr = (Elf64_Ehdr *)data;
    if (*(uint32_t *)ehdr->e_ident != ELF_MAGIC) {
        kprintf("run: not an ELF file\n");
        kfree(data);
        return;
    }
    if (ehdr->e_machine != 62) {
        kprintf("run: not x86_64\n");
        kfree(data);
        return;
    }
    if (ehdr->e_type != 2 && ehdr->e_type != 3) {
        kprintf("run: not an executable (type %u)\n", ehdr->e_type);
        kfree(data);
        return;
    }

    
    void *kstack = kmalloc(8192);
    if (kstack == NULL) {
        kprintf("run: out of memory\n");
        kfree(data);
        return;
    }
    syscall_kernel_rsp = (uint64_t)kstack + 8192;
    gdt_set_kernel_stack(syscall_kernel_rsp);

    
    uint64_t stack_phys = pmm_alloc_page();
    if (stack_phys == 0) {
        kprintf("run: out of memory\n");
        kfree(data);
        return;
    }
    uint64_t user_stack_va = 0x0000000000500000ULL;
    if (!vmm_map_page(user_stack_va, stack_phys,
                      VMM_FLAG_READ | VMM_FLAG_WRITE | VMM_FLAG_USER | VMM_FLAG_NX)) {
        kprintf("run: cannot map user stack\n");
        kfree(data);
        return;
    }
    uint64_t user_stack_top = user_stack_va + PMM_PAGE_SIZE;

    
    uint64_t entry = ehdr->e_entry;
    for (uint16_t i = 0; i < ehdr->e_phnum; i++) {
        Elf64_Phdr *phdr = (Elf64_Phdr *)((uint8_t *)data + ehdr->e_phoff +
                                           i * ehdr->e_phentsize);
        if (phdr->p_type != PT_LOAD) {
            continue;
        }

        uint64_t va_start = align_down_u64(phdr->p_vaddr, PMM_PAGE_SIZE);
        uint64_t va_end = align_up_u64(phdr->p_vaddr + phdr->p_memsz, PMM_PAGE_SIZE);
        uint64_t num_pages = (va_end - va_start) / PMM_PAGE_SIZE;

        uint64_t flags = VMM_FLAG_READ | VMM_FLAG_WRITE | VMM_FLAG_USER;
        if (!(phdr->p_flags & PF_X)) {
            flags |= VMM_FLAG_NX;
        }

        for (uint64_t pg = 0; pg < num_pages; pg++) {
            uint64_t virt = va_start + pg * PMM_PAGE_SIZE;
            uint64_t phys = pmm_alloc_page();
            if (phys == 0) {
                kprintf("run: out of memory\n");
                kfree(data);
                return;
            }
            if (!vmm_map_page(virt, phys, flags)) {
                kprintf("run: cannot map segment\n");
                kfree(data);
                return;
            }
        }

        
        uint8_t *dst = (uint8_t *)phdr->p_vaddr;
        if (phdr->p_filesz > 0) {
            memcpy(dst, (uint8_t *)data + phdr->p_offset, (size_t)phdr->p_filesz);
        }
        
        if (phdr->p_memsz > phdr->p_filesz) {
            memset(dst + phdr->p_filesz, 0, (size_t)(phdr->p_memsz - phdr->p_filesz));
        }
    }

    kfree(data);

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
          "r"(entry)
        : "memory"
    );
}
