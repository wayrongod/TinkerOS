#include "process.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "heap.h"
#include "vfs.h"

static struct process processes[PROCESS_MAX];
static int next_pid = 1;

void process_table_init(void) {
    memset(processes, 0, sizeof(processes));
    next_pid = 1;
    processes[0].pid = 0;
    process_set_name(&processes[0], "shell");
}

struct process *process_alloc(void) {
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
    return NULL;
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
