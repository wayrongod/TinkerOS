#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "console.h"
#include "elf.h"
#include "gdt.h"
#include "heap.h"
#include "interrupts.h"
#include "pmm.h"
#include "process.h"
#include "scheduler.h"
#include "tinkeros/boot_info.h"
#include "vfs.h"
#include "signal.h"
#include "vmm.h"

#define ELF_MAGIC 0x464C457F
#define PT_LOAD 1
#define PF_X 1
#define USER_STACK_VA 0x0000000000500000ULL
#define USER_ARG_MAX 16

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

static uint64_t align_up_u64(uint64_t value, uint64_t alignment) {
    return (value + alignment - 1) & ~(alignment - 1);
}

static uint64_t align_down_u64(uint64_t value, uint64_t alignment) {
    return value & ~(alignment - 1);
}

static uint64_t max_u64(uint64_t a, uint64_t b) {
    return a > b ? a : b;
}

static uint64_t min_u64(uint64_t a, uint64_t b) {
    return a < b ? a : b;
}

static void destroy_process(struct process *process) {
    if (process == NULL) {
        return;
    }

    process_release_image(process);
    if (process->kernel_stack_base != 0) {
        kfree((void *)(uintptr_t)process->kernel_stack_base);
    }
    process_release(process);
}

static bool map_process_page(struct process *process, uint64_t virtual_address,
                             uint64_t flags, uint8_t **destination) {
    uint64_t physical = pmm_alloc_page();
    if (physical == 0) {
        return false;
    }
    if (!process_add_page(process, physical)) {
        pmm_free_page(physical);
        return false;
    }
    if (!vmm_map_page_in(process->pml4, virtual_address, physical, flags)) {
        return false;
    }

    uint8_t *page = (uint8_t *)(uintptr_t)(TINKEROS_HHDM_BASE + physical);
    memset(page, 0, PMM_PAGE_SIZE);
    if (destination != NULL) {
        *destination = page;
    }
    return true;
}

static bool build_user_stack(uint8_t *page, uint64_t *stack_top,
                             const char *const *argv) {
    uint64_t pointers[USER_ARG_MAX];
    int argc = 0;
    uint8_t *cursor = page + PMM_PAGE_SIZE;

    if (argv != NULL) {
        while (argv[argc] != NULL && argc < USER_ARG_MAX) {
            size_t length = strlen(argv[argc]);
            if (length + 1 > (size_t)(cursor - page)) {
                break;
            }
            cursor -= length + 1;
            memcpy(cursor, argv[argc], length + 1);
            pointers[argc] = USER_STACK_VA
                           + (uint64_t)(cursor - page);
            argc++;
        }
    }

    uintptr_t aligned = (uintptr_t)cursor & ~(uintptr_t)7;
    uint64_t needed = (uint64_t)(argc + 2) * sizeof(uint64_t);
    if (aligned < (uintptr_t)page + needed) {
        return false;
    }

    uint64_t *stack = (uint64_t *)aligned;
    stack--;
    *stack = 0;
    for (int i = argc - 1; i >= 0; i--) {
        stack--;
        *stack = pointers[i];
    }
    stack--;
    *stack = (uint64_t)argc;

    *stack_top = USER_STACK_VA + (uint64_t)((uint8_t *)stack - page);
    return true;
}

static int map_image(struct process *process, const void *data, uint64_t size,
                     const char *path, const char *const *argv,
                     uint64_t *entry_out, uint64_t *stack_out) {
    if (size < sizeof(Elf64_Ehdr)) {
        kprintf("run: file too small\n");
        return -1;
    }

    Elf64_Ehdr *ehdr = (Elf64_Ehdr *)(uintptr_t)data;
    if (*(uint32_t *)ehdr->e_ident != ELF_MAGIC) {
        kprintf("run: not an ELF file\n");
        return -1;
    }
    if (ehdr->e_machine != 62) {
        kprintf("run: not x86_64\n");
        return -1;
    }
    if (ehdr->e_type != 2 && ehdr->e_type != 3) {
        kprintf("run: not an executable (type %u)\n", ehdr->e_type);
        return -1;
    }

    uint8_t *stack_page = NULL;
    uint64_t stack_flags = VMM_FLAG_READ | VMM_FLAG_WRITE | VMM_FLAG_USER
                         | VMM_FLAG_NX;
    if (!map_process_page(process, USER_STACK_VA, stack_flags, &stack_page)) {
        kprintf("run: cannot map user stack\n");
        return -1;
    }

    static const uint8_t sigtramp[] = { 0xB8, 0x18, 0x00, 0x00, 0x00, 0x0F, 0x05, 0xC3 };
    uint8_t *tramp_page = NULL;
    if (!map_process_page(process, SIGTRAMP_VA, VMM_FLAG_READ | VMM_FLAG_USER, &tramp_page)) {
        kprintf("run: cannot map signal trampoline\n");
        return -1;
    }
    memcpy(tramp_page, sigtramp, sizeof(sigtramp));

    uint64_t user_stack_top = 0;
    if (!build_user_stack(stack_page, &user_stack_top, argv)) {
        kprintf("run: arguments do not fit\n");
        return -1;
    }

    for (uint16_t i = 0; i < ehdr->e_phnum; i++) {
        Elf64_Phdr *phdr = (Elf64_Phdr *)((uint8_t *)(uintptr_t)data
                                          + ehdr->e_phoff
                                          + (size_t)i * ehdr->e_phentsize);
        if (phdr->p_type != PT_LOAD) {
            continue;
        }

        uint64_t va_start = align_down_u64(phdr->p_vaddr, PMM_PAGE_SIZE);
        uint64_t va_end = align_up_u64(phdr->p_vaddr + phdr->p_memsz,
                                       PMM_PAGE_SIZE);
        uint64_t flags = VMM_FLAG_READ | VMM_FLAG_WRITE | VMM_FLAG_USER;
        if ((phdr->p_flags & PF_X) == 0) {
            flags |= VMM_FLAG_NX;
        }

        for (uint64_t va = va_start; va < va_end; va += PMM_PAGE_SIZE) {
            uint8_t *page = NULL;
            if (!map_process_page(process, va, flags, &page)) {
                kprintf("run: cannot map segment\n");
                return -1;
            }

            uint64_t page_end = va + PMM_PAGE_SIZE;
            uint64_t file_begin = max_u64(va, phdr->p_vaddr);
            uint64_t file_end = min_u64(page_end,
                                        phdr->p_vaddr + phdr->p_filesz);
            if (file_end > file_begin) {
                uint64_t count = file_end - file_begin;
                uint64_t source = phdr->p_offset + (file_begin - phdr->p_vaddr);
                memcpy(page + (file_begin - va),
                       (uint8_t *)(uintptr_t)data + source, (size_t)count);
            }

            uint64_t zero_begin = max_u64(va,
                                          phdr->p_vaddr + phdr->p_filesz);
            uint64_t zero_end = min_u64(page_end,
                                        phdr->p_vaddr + phdr->p_memsz);
            if (zero_end > zero_begin) {
                memset(page + (zero_begin - va), 0,
                       (size_t)(zero_end - zero_begin));
            }
        }
    }

    process_set_name(process, path);
    *entry_out = ehdr->e_entry;
    *stack_out = user_stack_top;
    return 0;
}

static struct interrupt_frame *build_frame(struct process *process,
                                           uint64_t entry, uint64_t stack_top) {
    struct interrupt_frame *frame = (struct interrupt_frame *)
        (process->kernel_stack_top - sizeof(struct interrupt_frame));
    memset(frame, 0, sizeof(*frame));
    frame->rip = entry;
    frame->cs = GDT_USER_CODE_RPL3;
    frame->rflags = 0x202;
    frame->rsp = stack_top;
    frame->ss = GDT_USER_DATA_RPL3;
    process->frame = frame;
    return frame;
}

int elf_spawn(const char *path, const char *const *argv, int wait) {
    if (path == NULL) {
        kprintf("run: usage: run PATH\n");
        return -1;
    }

    void *data = NULL;
    uint64_t size = 0;
    if (!vfs_read_file(path, &data, &size)) {
        kprintf("run: cannot read %s\n", path);
        return -1;
    }

    const char *default_argv[2];
    if (argv == NULL) {
        default_argv[0] = path;
        default_argv[1] = NULL;
        argv = default_argv;
    }

    struct process *process = process_alloc();
    if (process == NULL) {
        kprintf("run: too many processes\n");
        kfree(data);
        return -1;
    }
    process->state = PROCESS_WAITING;
    process->parent_pid = scheduler_current() != NULL
                        ? scheduler_current()->pid : 0;

    process->pml4 = vmm_create_user_pml4();
    if (process->pml4 == 0) {
        kprintf("run: cannot create page table\n");
        kfree(data);
        destroy_process(process);
        return -1;
    }

    void *kstack = kmalloc((size_t)PROCESS_KERNEL_STACK_SIZE);
    if (kstack == NULL) {
        kprintf("run: out of memory\n");
        kfree(data);
        destroy_process(process);
        return -1;
    }
    process->kernel_stack_base = (uint64_t)(uintptr_t)kstack;
    process->kernel_stack_top = process->kernel_stack_base
                              + PROCESS_KERNEL_STACK_SIZE;

    uint64_t entry = 0;
    uint64_t user_stack_top = 0;
    if (map_image(process, data, size, path, argv,
                  &entry, &user_stack_top) < 0) {
        kfree(data);
        destroy_process(process);
        return -1;
    }

    kfree(data);
    build_frame(process, entry, user_stack_top);

    int pid = process->pid;
    if (wait) {
        scheduler_wait_for(pid);
    }
    process->state = PROCESS_READY;
    scheduler_yield();

    if (wait) {
        struct process *child = process_by_pid(pid);
        if (child != NULL && child->state == PROCESS_EXITED) {
            process_reap(child);
        }
    }
    return pid;
}

int elf_exec(struct process *process, const char *path,
             const char *const *argv) {
    if (process == NULL || path == NULL) {
        return -1;
    }

    void *data = NULL;
    uint64_t size = 0;
    if (!vfs_read_file(path, &data, &size)) {
        kprintf("exec: cannot read %s\n", path);
        return -1;
    }

    const char *default_argv[2];
    if (argv == NULL) {
        default_argv[0] = path;
        default_argv[1] = NULL;
        argv = default_argv;
    }

    struct process staging;
    memset(&staging, 0, sizeof(staging));
    staging.pml4 = vmm_create_user_pml4();
    if (staging.pml4 == 0) {
        kprintf("exec: cannot create page table\n");
        kfree(data);
        return -1;
    }

    uint64_t entry = 0;
    uint64_t user_stack_top = 0;
    if (map_image(&staging, data, size, path, argv,
                  &entry, &user_stack_top) < 0) {
        kfree(data);
        process_release_image(&staging);
        return -1;
    }
    kfree(data);

    void *new_kernel_stack = kmalloc((size_t)PROCESS_KERNEL_STACK_SIZE);
    if (new_kernel_stack == NULL) {
        kprintf("exec: out of memory\n");
        process_release_image(&staging);
        return -1;
    }

    struct process old_image;
    memset(&old_image, 0, sizeof(old_image));
    old_image.pml4 = process->pml4;
    old_image.page_count = process->page_count;
    for (size_t i = 0; i < process->page_count; i++) {
        old_image.pages[i] = process->pages[i];
    }

    process->pml4 = staging.pml4;
    process->page_count = staging.page_count;
    for (size_t i = 0; i < staging.page_count; i++) {
        process->pages[i] = staging.pages[i];
    }
    process_set_name(process, path);

    vmm_switch_address_space(process->pml4);
    process_release_image(&old_image);

    process->kernel_stack_base = (uint64_t)(uintptr_t)new_kernel_stack;
    process->kernel_stack_top = process->kernel_stack_base
                              + PROCESS_KERNEL_STACK_SIZE;

    build_frame(process, entry, user_stack_top);
    process->state = PROCESS_RUNNING;
    return 0;
}

void elf_run(const char *path) {
    elf_spawn(path, NULL, 1);
}

void elf_run_bg(const char *path) {
    elf_spawn(path, NULL, 0);
}
