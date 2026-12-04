#ifndef TINKEROS_PROCESS_H
#define TINKEROS_PROCESS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "interrupts.h"
#include <tinkeros/syscall.h>

#define PROCESS_MAX 16
#define PROCESS_NAME_LEN 32
#define PROCESS_KERNEL_STACK_SIZE 16384ULL
#define PROCESS_MAX_PAGES 128
#define PROCESS_MAX_FILES 16
#define PROCESS_FILE_PATH_LEN 128

enum process_file_kind {
    PROCESS_FILE_FREE = 0,
    PROCESS_FILE_CONSOLE,
    PROCESS_FILE_REGULAR,
    PROCESS_FILE_PIPE_READ,
    PROCESS_FILE_PIPE_WRITE
};

struct process_file {
    enum process_file_kind kind;
    char path[PROCESS_FILE_PATH_LEN];
    uint8_t *data;
    uint64_t size;
    uint64_t offset;
    bool writable;
    bool append;
    bool dirty;
    int pipe_id;
};

enum process_state {
    PROCESS_FREE,
    PROCESS_READY,
    PROCESS_RUNNING,
    PROCESS_WAITING,
    PROCESS_EXITED
};

struct process {
    int pid;
    enum process_state state;
    char name[PROCESS_NAME_LEN];
    uint64_t pml4;
    uint64_t kernel_stack_base;
    uint64_t kernel_stack_top;
    struct interrupt_frame *frame;
    int parent_pid;
    int wait_pid;
    int wait_pipe;
    uint64_t exit_code;
    uint64_t pages[PROCESS_MAX_PAGES];
    size_t page_count;
    struct process_file files[PROCESS_MAX_FILES];
    uint64_t signal_handlers[NSIG];
    uint32_t pending_signals;
    uint32_t blocked_signals;
    struct interrupt_frame saved_signal_frame;
};

void process_table_init(void);
struct process *process_alloc(void);
void process_release(struct process *process);
struct process *process_by_pid(int pid);
struct process *process_at(size_t index);
size_t process_index(const struct process *process);
void process_set_name(struct process *process, const char *name);
void process_init_fds(struct process *process);
bool process_add_page(struct process *process, uint64_t physical);
void process_close_files(struct process *process);
bool process_copy_files(const struct process *source,
                        struct process *destination);
void process_release_image(struct process *process);
void process_replace_page(struct process *process, uint64_t old_physical,
                          uint64_t new_physical);
void process_reap(struct process *process);

#endif
