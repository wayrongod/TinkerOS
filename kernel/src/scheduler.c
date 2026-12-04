#include "scheduler.h"

#include <stddef.h>
#include <stdint.h>

#include "console.h"
#include "gdt.h"
#include "heap.h"
#include "pmm.h"
#include "signal.h"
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
        if (process->wait_pid == finished->pid
         || (process->wait_pid == -1
             && process->pid == finished->parent_pid)) {
            process->state = PROCESS_READY;
            process->wait_pid = 0;
        }
    }
}

static void reparent_children(struct process *parent) {
    for (size_t i = 0; i < PROCESS_MAX; i++) {
        struct process *process = process_at(i);
        if (process == NULL || process == parent
         || process->state == PROCESS_FREE
         || process->parent_pid != parent->pid) {
            continue;
        }
        if (process->state == PROCESS_EXITED) {
            process_reap(process);
        } else {
            process->parent_pid = 0;
        }
    }
}

static void release_resources(struct process *process) {
    if (process == NULL || process == process_at(0)) {
        return;
    }

    process_close_files(process);
    process_release_image(process);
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

static void kill_now(struct process *process, uint64_t code) {
    if (process == NULL || process->state == PROCESS_FREE
     || process->state == PROCESS_EXITED) {
        return;
    }
    process->state = PROCESS_EXITED;
    process->exit_code = code;
    process->pending_signals = 0;
    reparent_children(process);
    wake_waiters(process);
    release_resources(process);
    scheduler_wake_signal(process->pid);
    if (process->parent_pid == 0) {
        process_reap(process);
    }
}

struct interrupt_frame *scheduler_schedule(struct interrupt_frame *frame) {
    struct process *current = current_process;
    if (current == NULL) {
        return frame;
    }

    if (syscall_deferred_stack_free != 0) {
        kfree((void *)(uintptr_t)syscall_deferred_stack_free);
        syscall_deferred_stack_free = 0;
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

    struct process *dead = NULL;
    if (exiting) {
        current->state = PROCESS_EXITED;
        reparent_children(current);
        wake_waiters(current);
        dead = current;
    }

    struct process *next = find_next_ready();
    if (next == NULL) {
        if (current->state != PROCESS_EXITED) {
            next = current;
        } else {
            next = process_at(0);
            if (next != NULL && next->state == PROCESS_EXITED) {
                next = NULL;
            }
            if (next != NULL) {
                next->state = PROCESS_READY;
            }
        }
    }
    if (next == NULL) {
        return frame;
    }

    int inject_sig = 0;
    while (next != NULL) {
        int sig = signal_pick(next);
        if (sig == 0) {
            break;
        }
        int act = signal_action(next, sig);
        if (act == SA_TERMINATE) {
            kill_now(next, 128 + (uint64_t)sig);
            next = find_next_ready();
            if (next == NULL) {
                if (current->state != PROCESS_EXITED) {
                    next = current;
                } else {
                    next = process_at(0);
                    if (next != NULL && next->state == PROCESS_EXITED) {
                        next = NULL;
                    }
                    if (next != NULL) {
                        next->state = PROCESS_READY;
                    }
                }
            }
        } else if (act == SA_HANDLER) {
            inject_sig = sig;
            break;
        } else {
            break;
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

    if (dead != NULL) {
        uint64_t dead_stack = dead->kernel_stack_base;
        release_resources(dead);
        if (dead->parent_pid == 0) {
            process_reap(dead);
        } else {
            dead->kernel_stack_base = dead_stack;
        }
    }

    if (inject_sig != 0) {
        signal_inject(next, inject_sig);
    }

    if (next->frame == NULL) {
        return frame;
    }
    return next->frame;
}

void scheduler_wake_pipe(int pipe_id) {
    if (pipe_id < 0) {
        return;
    }

    for (size_t i = 0; i < PROCESS_MAX; i++) {
        struct process *process = process_at(i);
        if (process == NULL || process->state != PROCESS_WAITING) {
            continue;
        }
        if (process->wait_pipe != pipe_id) {
            continue;
        }
        process->wait_pipe = -1;
        process->state = PROCESS_READY;
    }
}

void scheduler_wake_signal(int pid) {
    if (pid < 0) {
        return;
    }
    for (size_t i = 0; i < PROCESS_MAX; i++) {
        struct process *process = process_at(i);
        if (process == NULL || process->state != PROCESS_WAITING) {
            continue;
        }
        if (process->pid != pid) {
            continue;
        }
        process->wait_pipe = -1;
        process->state = PROCESS_READY;
    }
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
