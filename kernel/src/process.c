#include "process.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "heap.h"
#include "pmm.h"
#include "vfs.h"
#include "vmm.h"

static struct process processes[PROCESS_MAX];
static int next_pid = 1;

void process_table_init(void) {
    memset(processes, 0, sizeof(processes));
    next_pid = 1;
    processes[0].pid = 0;
    process_set_name(&processes[0], "shell");
}

struct process *process_alloc(void) {
    for (;;) {
        for (size_t i = 1; i < PROCESS_MAX; i++) {
            struct process *process = &processes[i];
            if (process->state != PROCESS_FREE) {
                continue;
            }

            memset(process, 0, sizeof(*process));
            process->pid = next_pid++;
            process->state = PROCESS_WAITING;
            process_set_name(process, "process");
            return process;
        }

        bool reaped = false;
        for (size_t i = 1; i < PROCESS_MAX; i++) {
            if (processes[i].state == PROCESS_EXITED) {
                process_reap(&processes[i]);
                reaped = true;
                break;
            }
        }
        if (!reaped) {
            return NULL;
        }
    }
}

void process_release(struct process *process) {
    if (process == NULL || process == &processes[0]) {
        return;
    }

    memset(process, 0, sizeof(*process));
    process->state = PROCESS_FREE;
}

struct process *process_by_pid(int pid) {
    for (size_t i = 0; i < PROCESS_MAX; i++) {
        if (processes[i].state != PROCESS_FREE && processes[i].pid == pid) {
            return &processes[i];
        }
    }
    return NULL;
}

struct process *process_at(size_t index) {
    if (index >= PROCESS_MAX) {
        return NULL;
    }
    return &processes[index];
}

size_t process_index(const struct process *process) {
    if (process == NULL || process < processes
     || process >= processes + PROCESS_MAX) {
        return 0;
    }
    return (size_t)(process - processes);
}

void process_set_name(struct process *process, const char *name) {
    if (process == NULL || name == NULL) {
        return;
    }

    size_t i = 0;
    for (; i + 1 < PROCESS_NAME_LEN && name[i] != '\0'; i++) {
        process->name[i] = name[i];
    }
    process->name[i] = '\0';
}

bool process_add_page(struct process *process, uint64_t physical) {
    if (process == NULL || process->page_count >= PROCESS_MAX_PAGES) {
        return false;
    }

    process->pages[process->page_count++] = physical;
    return true;
}

void process_release_image(struct process *process) {
    if (process == NULL || process == &processes[0]) {
        return;
    }

    for (size_t i = 0; i < process->page_count; i++) {
        if (process->pages[i] != 0) {
            pmm_free_page(process->pages[i]);
        }
    }
    process->page_count = 0;

    uint64_t kernel_pml4 = processes[0].pml4;
    if (process->pml4 != 0 && process->pml4 != kernel_pml4) {
        vmm_destroy_user_pml4(process->pml4);
    }
    process->pml4 = 0;
}

void process_reap(struct process *process) {
    if (process == NULL || process == &processes[0]) {
        return;
    }
    if (process->kernel_stack_base != 0) {
        kfree((void *)(uintptr_t)process->kernel_stack_base);
    }
    memset(process, 0, sizeof(*process));
    process->state = PROCESS_FREE;
}

static void free_file_copies(struct process *process) {
    for (size_t i = 0; i < PROCESS_MAX_FILES; i++) {
        struct process_file *file = &process->files[i];
        if (file->data != NULL) {
            kfree(file->data);
        }
        memset(file, 0, sizeof(*file));
    }
}

bool process_copy_files(const struct process *source,
                        struct process *destination) {
    if (source == NULL || destination == NULL) {
        return false;
    }

    for (size_t i = 0; i < PROCESS_MAX_FILES; i++) {
        const struct process_file *src = &source->files[i];
        struct process_file *dst = &destination->files[i];
        if (!src->used) {
            continue;
        }

        *dst = *src;
        dst->data = NULL;
        dst->dirty = false;
        if (src->data != NULL && src->size > 0) {
            dst->data = kmalloc((size_t)src->size);
            if (dst->data == NULL) {
                free_file_copies(destination);
                return false;
            }
            memcpy(dst->data, src->data, (size_t)src->size);
        }
    }
    return true;
}

void process_close_files(struct process *process) {
    if (process == NULL) {
        return;
    }

    for (size_t i = 0; i < PROCESS_MAX_FILES; i++) {
        struct process_file *file = &process->files[i];
        if (file->used && file->writable && file->dirty) {
            vfs_write(file->path, file->data, file->size);
        }
        if (file->data != NULL) {
            kfree(file->data);
        }
        memset(file, 0, sizeof(*file));
    }
}
