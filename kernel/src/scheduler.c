#include "scheduler.h"

#include <stddef.h>
#include <stdint.h>

#include "console.h"
#include "gdt.h"
#include "heap.h"
#include "pmm.h"
#include "syscall.h"
#include "vmm.h"

static struct process *current_process;
static uint64_t exit_requested;
static uint64_t requested_exit_code;

static const char *state_name(enum process_state state) {
    switch (state) {
        case PROCESS_FREE:
            return "free";
        case PROCESS_READY:
            return "ready";
        case PROCESS_RUNNING:
            return "running";
        case PROCESS_WAITING:
            return "waiting";
        case PROCESS_EXITED:
            return "exited";
        default:
            return "unknown";
    }
}

static uint64_t read_cr3(void) {
    uint64_t value;
    __asm__ volatile("mov %%cr3, %0" : "=r"(value));
    return value;
}

static void write_cr3(uint64_t value) {
    __asm__ volatile("mov %0, %%cr3" :: "r"(value) : "memory");
}

static struct process *find_next_ready(void) {
    size_t start = process_index(current_process) + 1;
    if (start >= PROCESS_MAX) {
        start = 0;
    }

    for (size_t n = 0; n < PROCESS_MAX; n++) {
        struct process *process = process_at((start + n) % PROCESS_MAX);
        if (process != NULL && process->state == PROCESS_READY) {
            return process;
        }
    }
    return NULL;
}

static void wake_waiters(struct process *finished) {
    for (size_t i = 0; i < PROCESS_MAX; i++) {
        struct process *process = process_at(i);
        if (process == NULL || process->state != PROCESS_WAITING) {
            continue;
        }
        if (process->wait_pid == finished->pid) {
            process->state = PROCESS_READY;
            process->wait_pid = 0;
        }
    }
}

static void release_resources(struct process *process) {
    if (process == NULL || process->pml4 == 0) {
        return;
    }

    process_close_files(process);

    for (size_t i = 0; i < process->page_count; i++) {
        if (process->pages[i] != 0) {
            pmm_free_page(process->pages[i]);
        }
    }

    uint64_t kernel_pml4 = process_at(0)->pml4;
    if (process->pml4 != kernel_pml4) {
        vmm_destroy_user_pml4(process->pml4);
    }
}

void scheduler_init(uint64_t boot_stack_top) {
    process_table_init();
    current_process = process_at(0);
    current_process->state = PROCESS_RUNNING;
    current_process->pml4 = read_cr3();
    current_process->kernel_stack_top = boot_stack_top;
    current_process->frame = NULL;
    exit_requested = 0;
    requested_exit_code = 0;
}

struct process *scheduler_current(void) {
    return current_process;
}

void scheduler_request_exit(uint64_t code) {
    __asm__ volatile("cli" : : : "memory");
    exit_requested = 1;
    requested_exit_code = code;
}

void scheduler_yield(void) {
    __asm__ volatile("cli; int $0xff" : : : "memory");
}

void scheduler_wait_for(int pid) {
    if (current_process == NULL || pid <= 0) {
        return;
    }

    __asm__ volatile("cli" : : : "memory");
    current_process->wait_pid = pid;
    current_process->state = PROCESS_WAITING;
}

struct interrupt_frame *scheduler_schedule(struct interrupt_frame *frame) {
    struct process *current = current_process;
    if (current == NULL) {
        return frame;
    }

    current->frame = frame;

    bool exiting = exit_requested != 0;
    if (exiting) {
        current->exit_code = requested_exit_code;
        exit_requested = 0;
        requested_exit_code = 0;
        syscall_exit_requested = 0;
    } else if (current->state == PROCESS_RUNNING) {
        current->state = PROCESS_READY;
    }

    uint64_t old_pml4 = 0;
    uint64_t old_stack_base = 0;
    size_t old_page_count = 0;
    uint64_t old_pages[PROCESS_MAX_PAGES];
    bool cleanup = false;

    if (exiting) {
        old_pml4 = current->pml4;
        old_stack_base = current->kernel_stack_base;
        old_page_count = current->page_count;
        for (size_t i = 0; i < old_page_count; i++) {
            old_pages[i] = current->pages[i];
        }
        current->state = PROCESS_EXITED;
        wake_waiters(current);
        cleanup = true;
    }

    struct process *next = find_next_ready();
    if (next == NULL) {
        if (current->state != PROCESS_EXITED) {
            next = current;
        } else {
            next = process_at(0);
            if (next != NULL && next->state != PROCESS_EXITED) {
                next->state = PROCESS_READY;
            }
        }
    }
    if (next == NULL) {
        return frame;
    }

    current_process = next;
    next->state = PROCESS_RUNNING;

    if (read_cr3() != next->pml4) {
        vmm_map_current_stack(next->pml4);
        write_cr3(next->pml4);
    }
    if (next->kernel_stack_top != 0) {
        gdt_set_kernel_stack(next->kernel_stack_top);
        syscall_kernel_rsp = next->kernel_stack_top;
    }

    if (cleanup) {
        struct process *dead = current;
        for (size_t i = 0; i < old_page_count; i++) {
            dead->pages[i] = old_pages[i];
        }
        dead->page_count = old_page_count;
        dead->pml4 = old_pml4;
        dead->kernel_stack_base = old_stack_base;
        release_resources(dead);
        process_release(dead);
    }

    if (next->frame == NULL) {
        return frame;
    }
    return next->frame;
}

void scheduler_dump(void) {
    kprintf("PID STATE  NAME CR3\n");
    for (size_t i = 0; i < PROCESS_MAX; i++) {
        struct process *process = process_at(i);
        if (process == NULL || process->state == PROCESS_FREE) {
            continue;
        }
        kprintf("%d %s %s 0x%lx\n",
                process->pid,
                state_name(process->state),
                process->name,
                (unsigned long)process->pml4);
    }
}
