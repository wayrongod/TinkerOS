#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "console.h"
#include "elf.h"
#include "fat32.h"
#include "gdt.h"
#include "heap.h"
#include "keyboard.h"
#include "pipe.h"
#include "process.h"
#include "scheduler.h"
#include "serial.h"
#include "timer.h"
#include "signal.h"
#include "syscall.h"
#include "vfs.h"
#include "vmm.h"

extern void syscall_entry(void);

uint64_t syscall_kernel_rsp;
uint64_t syscall_exit_requested;
uint64_t syscall_switch_frame;
uint64_t syscall_deferred_stack_free;
uint64_t syscall_user_rsp;
uint64_t syscall_user_rip;
uint64_t syscall_user_rflags;
uint64_t syscall_user_rbx;
uint64_t syscall_user_rbp;
uint64_t syscall_user_r12;
uint64_t syscall_user_r13;
uint64_t syscall_user_r14;
uint64_t syscall_user_r15;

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

static int console_getchar(void) {
    for (;;) {
        int character = keyboard_getchar();
        if (character >= 0) {
            return character;
        }

        character = serial_trygetc();
        if (character >= 0) {
            return character;
        }

        __asm__ volatile("sti; hlt" : : : "memory");
    }
}

static struct process_file *fd_entry(struct process *process, uint64_t fd) {
    if (process == NULL || fd >= PROCESS_MAX_FILES) {
        return NULL;
    }

    struct process_file *file = &process->files[fd];
    return file->kind != PROCESS_FILE_FREE ? file : NULL;
}

static int fd_alloc(struct process *process, uint64_t start) {
    for (uint64_t i = start; i < PROCESS_MAX_FILES; i++) {
        if (process->files[i].kind == PROCESS_FILE_FREE) {
            return (int)i;
        }
    }
    return -1;
}

static int open_file(struct process *process, const char *path, uint64_t flags) {
    if (process == NULL || path == NULL || path[0] == '\0') {
        return -1;
    }
    if ((flags & ~(uint64_t)(TINKER_OPEN_WRITE | TINKER_OPEN_CREATE
                            | TINKER_OPEN_TRUNC | TINKER_OPEN_APPEND)) != 0) {
        return -1;
    }

    bool writable = (flags & (TINKER_OPEN_WRITE | TINKER_OPEN_CREATE
                            | TINKER_OPEN_TRUNC | TINKER_OPEN_APPEND)) != 0;
    bool append = (flags & TINKER_OPEN_APPEND) != 0;

    void *data = NULL;
    uint64_t size = 0;
    bool exists = vfs_read_file(path, &data, &size);

    if (!exists) {
        if ((flags & TINKER_OPEN_CREATE) == 0) {
            return -1;
        }
        if (!vfs_create(path)) {
            return -1;
        }
        data = NULL;
        size = 0;
    } else if ((flags & TINKER_OPEN_TRUNC) != 0) {
        kfree(data);
        data = NULL;
        size = 0;
    }

    int fd = fd_alloc(process, 3);
    if (fd < 0) {
        kfree(data);
        return -1;
    }

    struct process_file *file = &process->files[fd];
    memset(file, 0, sizeof(*file));
    file->kind = PROCESS_FILE_REGULAR;
    file->data = data;
    file->size = size;
    file->offset = append ? size : 0;
    file->writable = writable;
    file->append = append;
    file->dirty = (flags & TINKER_OPEN_TRUNC) != 0;
    size_t path_length = 0;
    while (path[path_length] != '\0'
        && path_length + 1 < PROCESS_FILE_PATH_LEN) {
        file->path[path_length] = path[path_length];
        path_length++;
    }
    file->path[path_length] = '\0';
    return fd;
}

static int fd_release(struct process_file *file) {
    if (file == NULL) {
        return -1;
    }

    int result = 0;
    switch (file->kind) {
        case PROCESS_FILE_REGULAR:
            if (file->writable && file->dirty
             && !vfs_write(file->path, file->data, file->size)) {
                result = -1;
            }
            kfree(file->data);
            break;
        case PROCESS_FILE_PIPE_READ:
            pipe_drop_ref(file->pipe_id, 0);
            break;
        case PROCESS_FILE_PIPE_WRITE:
            pipe_drop_ref(file->pipe_id, 1);
            break;
        case PROCESS_FILE_FREE:
        case PROCESS_FILE_CONSOLE:
        default:
            break;
    }

    memset(file, 0, sizeof(*file));
    return result;
}

static int close_file(struct process *process, uint64_t fd) {
    return fd_release(fd_entry(process, fd));
}

static int read_file(struct process *process, struct process_file *file,
                     void *buffer, uint64_t count) {
    (void)process;
    if (file == NULL || buffer == NULL || file->offset >= file->size) {
        return 0;
    }

    uint64_t available = file->size - file->offset;
    if (count > available) {
        count = available;
    }
    memcpy(buffer, file->data + file->offset, (size_t)count);
    file->offset += count;
    return (int)count;
}

static int write_file(struct process *process, struct process_file *file,
                      const void *buffer, uint64_t count) {
    (void)process;
    if (file == NULL || buffer == NULL) {
        return -1;
    }
    if (!file->writable) {
        return -1;
    }
    if (count == 0) {
        return 0;
    }
    if (file->append) {
        file->offset = file->size;
    }

    uint64_t end = file->offset + count;
    if (end < file->offset) {
        return -1;
    }

    if (end > file->size) {
        uint8_t *new_data = kmalloc((size_t)end);
        if (new_data == NULL) {
            return -1;
        }
        if (file->size > 0 && file->data != NULL) {
            memcpy(new_data, file->data, (size_t)file->size);
        }
        if (end > file->size) {
            memset(new_data + file->size, 0, (size_t)(end - file->size));
        }
        if (file->data != NULL) {
            kfree(file->data);
        }
        file->data = new_data;
        file->size = end;
    }

    memcpy(file->data + file->offset, buffer, (size_t)count);
    file->offset += count;
    file->dirty = true;
    return (int)count;
}

static int seek_file(struct process *process, uint64_t fd, int64_t offset,
                     uint64_t whence) {
    struct process_file *file = fd_entry(process, fd);
    if (file == NULL || file->kind != PROCESS_FILE_REGULAR) {
        return -1;
    }

    int64_t base = 0;
    if (whence == TINKER_SEEK_CUR) {
        base = (int64_t)file->offset;
    } else if (whence == TINKER_SEEK_END) {
        base = (int64_t)file->size;
    } else if (whence != TINKER_SEEK_SET) {
        return -1;
    }

    int64_t result = base + offset;
    if (result < 0) {
        return -1;
    }
    if (!file->writable && (uint64_t)result > file->size) {
        return -1;
    }
    file->offset = (uint64_t)result;
    return (int)file->offset;
}

static int pipe_read_blocking(struct process *process, int pipe_id,
                              void *buffer, uint64_t count) {
    if (count == 0) {
        return 0;
    }

    for (;;) {
        size_t available = pipe_available(pipe_id);
        if (available > 0) {
            if (count > available) {
                count = available;
            }
            int read = pipe_read_data(pipe_id, buffer, (size_t)count);
            if (process != NULL) {
                process->wait_pipe = -1;
            }
            return read;
        }
        if (pipe_write_refs(pipe_id) == 0) {
            return 0;
        }
        if (process == NULL) {
            return -1;
        }
        process->wait_pipe = pipe_id;
        process->state = PROCESS_WAITING;
        scheduler_yield();
    }
}

static int pipe_write_blocking(struct process *process, int pipe_id,
                               const void *buffer, uint64_t count) {
    if (count == 0) {
        return 0;
    }

    for (;;) {
        if (pipe_read_refs(pipe_id) == 0) {
            return -1;
        }
        size_t space = pipe_space(pipe_id);
        if (space > 0) {
            if (count > space) {
                count = space;
            }
            int written = pipe_write_data(pipe_id, buffer, (size_t)count);
            if (process != NULL) {
                process->wait_pipe = -1;
            }
            return written;
        }
        if (process == NULL) {
            return -1;
        }
        process->wait_pipe = pipe_id;
        process->state = PROCESS_WAITING;
        scheduler_yield();
    }
}

static int read_descriptor(struct process *process, struct process_file *file,
                           void *buffer, uint64_t count) {
    if (file == NULL || buffer == NULL) {
        return -1;
    }

    switch (file->kind) {
        case PROCESS_FILE_CONSOLE:
            if (count == 0) {
                return 0;
            }
            ((char *)buffer)[0] = (char)console_getchar();
            return 1;
        case PROCESS_FILE_REGULAR:
            return read_file(process, file, buffer, count);
        case PROCESS_FILE_PIPE_READ:
            return pipe_read_blocking(process, file->pipe_id, buffer, count);
        case PROCESS_FILE_PIPE_WRITE:
        case PROCESS_FILE_FREE:
        default:
            return -1;
    }
}

static int write_descriptor(struct process *process, struct process_file *file,
                            const void *buffer, uint64_t count) {
    if (file == NULL || buffer == NULL) {
        return -1;
    }

    switch (file->kind) {
        case PROCESS_FILE_CONSOLE:
            if (count == 0) {
                return 0;
            }
            for (uint64_t i = 0; i < count; i++) {
                console_putc(((const char *)buffer)[i]);
            }
            return (int)count;
        case PROCESS_FILE_REGULAR:
            return write_file(process, file, buffer, count);
        case PROCESS_FILE_PIPE_WRITE:
            return pipe_write_blocking(process, file->pipe_id, buffer, count);
        case PROCESS_FILE_PIPE_READ:
        case PROCESS_FILE_FREE:
        default:
            return -1;
    }
}

#define POLL_MAX_FDS 32

static int poll_fd(struct process *process, int fd, int events) {
    struct process_file *file = fd_entry(process, (uint64_t)fd);
    if (file == NULL) {
        return POLLNVAL;
    }

    int revents = 0;
    switch (file->kind) {
        case PROCESS_FILE_CONSOLE:
            if ((events & POLLIN) != 0 && fd == 0
             && (keyboard_pending() || serial_pending())) {
                revents |= POLLIN;
            }
            if ((events & POLLOUT) != 0) {
                revents |= POLLOUT;
            }
            break;
        case PROCESS_FILE_REGULAR:
            if ((events & POLLIN) != 0 && file->offset < file->size) {
                revents |= POLLIN;
            }
            if ((events & POLLOUT) != 0 && file->writable) {
                revents |= POLLOUT;
            }
            break;
        case PROCESS_FILE_PIPE_READ:
            if ((events & POLLIN) != 0 && pipe_available(file->pipe_id) > 0) {
                revents |= POLLIN;
            }
            if (pipe_write_refs(file->pipe_id) == 0) {
                revents |= POLLHUP;
            }
            break;
        case PROCESS_FILE_PIPE_WRITE:
            if ((events & POLLOUT) != 0 && pipe_space(file->pipe_id) > 0) {
                revents |= POLLOUT;
            }
            if (pipe_read_refs(file->pipe_id) == 0) {
                revents |= POLLERR;
            }
            break;
        case PROCESS_FILE_FREE:
        default:
            revents |= POLLNVAL;
            break;
    }
    return revents;
}

static int poll_revents_mask = POLLIN | POLLOUT | POLLERR | POLLHUP | POLLNVAL;

static int do_poll(struct process *process, struct pollfd *fds, size_t nfds,
                   long timeout_ms) {
    uint64_t start = timer_ticks();
    uint64_t timeout_ticks = UINT64_MAX;
    if (timeout_ms >= 0) {
        timeout_ticks = ((uint64_t)timeout_ms * TIMER_HZ) / 1000ULL;
    }

    for (;;) {
        int ready = 0;
        for (size_t i = 0; i < nfds; i++) {
            int revents = poll_fd(process, fds[i].fd, fds[i].events);
            fds[i].revents = (short)revents;
            if ((revents & poll_revents_mask) != 0) {
                ready++;
            }
        }

        if (ready > 0 || timeout_ms == 0) {
            return ready;
        }
        if (timeout_ms >= 0
         && timer_ticks() - start >= timeout_ticks) {
            return 0;
        }

        scheduler_yield();
    }
}

static int do_poll_syscall(struct process *process, uint64_t fds_addr,
                           uint64_t nfds, int64_t timeout_ms,
                           struct pollfd *user_fds) {
    if (process == NULL || user_fds == NULL) {
        return -1;
    }
    if (nfds > POLL_MAX_FDS) {
        return -1;
    }

    struct pollfd fds[POLL_MAX_FDS];
    if (nfds > 0) {
        memcpy(fds, user_fds, nfds * sizeof(struct pollfd));
    }

    int result = do_poll(process, fds, nfds, (long)timeout_ms);

    if (nfds > 0) {
        memcpy(user_fds, fds, nfds * sizeof(struct pollfd));
    }
    (void)fds_addr;
    return result;
}

static void fdset_set(struct tinker_fd_set *set, int fd) {
    if (set != NULL && fd >= 0 && fd < FD_SETSIZE) {
        set->bits[fd / 64] |= (1ULL << (fd % 64));
    }
}

static void fdset_clear(struct tinker_fd_set *set, int fd) {
    if (set != NULL && fd >= 0 && fd < FD_SETSIZE) {
        set->bits[fd / 64] &= ~(1ULL << (fd % 64));
    }
}

static int fdset_isset(const struct tinker_fd_set *set, int fd) {
    if (set == NULL || fd < 0 || fd >= FD_SETSIZE) {
        return 0;
    }
    return (set->bits[fd / 64] & (1ULL << (fd % 64))) != 0;
}

static int do_select(struct process *process, int nfds,
                     struct tinker_fd_set *readfds,
                     struct tinker_fd_set *writefds,
                     struct tinker_fd_set *exceptfds,
                     long timeout_ms) {
    uint64_t start = timer_ticks();
    uint64_t timeout_ticks = UINT64_MAX;
    if (timeout_ms >= 0) {
        timeout_ticks = ((uint64_t)timeout_ms * TIMER_HZ) / 1000ULL;
    }

    struct tinker_fd_set in_read = readfds != NULL ? *readfds : (struct tinker_fd_set){0};
    struct tinker_fd_set in_write = writefds != NULL ? *writefds : (struct tinker_fd_set){0};
    struct tinker_fd_set in_except = exceptfds != NULL ? *exceptfds : (struct tinker_fd_set){0};

    if (nfds < 0) {
        nfds = 0;
    }
    if (nfds > FD_SETSIZE) {
        nfds = FD_SETSIZE;
    }

    for (;;) {
        struct tinker_fd_set out_read = {0};
        struct tinker_fd_set out_write = {0};
        struct tinker_fd_set out_except = {0};
        int ready = 0;

        for (int fd = 0; fd < nfds; fd++) {
            int events = 0;
            if (fdset_isset(&in_read, fd)) {
                events |= POLLIN;
            }
            if (fdset_isset(&in_write, fd)) {
                events |= POLLOUT;
            }
            int revents = poll_fd(process, fd, events | POLLERR | POLLHUP);
            if (fdset_isset(&in_read, fd)
             && (revents & (POLLIN | POLLHUP)) != 0) {
                fdset_set(&out_read, fd);
                ready++;
            }
            if (fdset_isset(&in_write, fd) && (revents & POLLOUT) != 0) {
                fdset_set(&out_write, fd);
                ready++;
            }
            if (fdset_isset(&in_except, fd) && (revents & POLLERR) != 0) {
                fdset_set(&out_except, fd);
                ready++;
            }
            (void)fdset_clear;
        }

        if (ready > 0 || timeout_ms == 0
         || (timeout_ms >= 0 && timer_ticks() - start >= timeout_ticks)) {
            if (readfds != NULL) {
                *readfds = out_read;
            }
            if (writefds != NULL) {
                *writefds = out_write;
            }
            if (exceptfds != NULL) {
                *exceptfds = out_except;
            }
            return ready;
        }

        scheduler_yield();
    }
}

static int read_directory(const char *path, uint64_t index,
                          struct tinker_dirent *out) {
    if (out == NULL) {
        return -1;
    }

    fat32_entry_t entries[32];
    int count = fat32_readdir(path == NULL ? "/" : path, entries, 32);
    if (index >= (uint64_t)count) {
        return 0;
    }

    memset(out, 0, sizeof(*out));
    size_t name_length = 0;
    while (name_length + 1 < sizeof(out->name)
        && entries[index].name[name_length] != '\0') {
        out->name[name_length] = entries[index].name[name_length];
        name_length++;
    }
    out->name[name_length] = '\0';
    out->size = entries[index].size;
    out->attr = entries[index].attr;
    return 1;
}

static int read_process_info(uint64_t index, struct tinker_procinfo *out) {
    if (out == NULL) {
        return -1;
    }

    struct process *process = process_at((size_t)index);
    if (process == NULL || process->state == PROCESS_FREE) {
        return 0;
    }

    memset(out, 0, sizeof(*out));
    out->pid = process->pid;
    out->state = (int)process->state;
    out->pml4 = process->pml4;
    size_t name_length = 0;
    while (name_length + 1 < sizeof(out->name)
        && process->name[name_length] != '\0') {
        out->name[name_length] = process->name[name_length];
        name_length++;
    }
    out->name[name_length] = '\0';
    return 1;
}

static void discard_process(struct process *process) {
    process_release_image(process);
    process_reap(process);
}

static int fork_process(struct process *parent) {
    if (parent == NULL) {
        return -1;
    }

    struct process *child = process_alloc();
    if (child == NULL) {
        return -1;
    }
    child->parent_pid = parent->pid;
    process_set_name(child, parent->name);

    child->pml4 = vmm_create_user_pml4();
    if (child->pml4 == 0) {
        process_reap(child);
        return -1;
    }

    size_t page_count = 0;
    if (!vmm_clone_user_pml4_cow(parent->pml4, child->pml4, child->pages,
                             &page_count, PROCESS_MAX_PAGES)) {
        child->page_count = page_count;
        discard_process(child);
        return -1;
    }
    child->page_count = page_count;
    vmm_tlb_flush();

    void *kernel_stack = kmalloc((size_t)PROCESS_KERNEL_STACK_SIZE);
    if (kernel_stack == NULL) {
        discard_process(child);
        return -1;
    }
    child->kernel_stack_base = (uint64_t)(uintptr_t)kernel_stack;
    child->kernel_stack_top = child->kernel_stack_base
                            + PROCESS_KERNEL_STACK_SIZE;

    memcpy(child->signal_handlers, parent->signal_handlers,
           sizeof(child->signal_handlers));
    child->blocked_signals = parent->blocked_signals;
    child->pending_signals = 0;

    if (!process_copy_files(parent, child)) {
        discard_process(child);
        return -1;
    }

    struct interrupt_frame *frame = (struct interrupt_frame *)
        (child->kernel_stack_top - sizeof(struct interrupt_frame));
    memset(frame, 0, sizeof(*frame));
    frame->rip = syscall_user_rip;
    frame->rsp = syscall_user_rsp;
    frame->rflags = 0x202;
    frame->cs = GDT_USER_CODE_RPL3;
    frame->ss = GDT_USER_DATA_RPL3;
    frame->rbx = syscall_user_rbx;
    frame->rbp = syscall_user_rbp;
    frame->r12 = syscall_user_r12;
    frame->r13 = syscall_user_r13;
    frame->r14 = syscall_user_r14;
    frame->r15 = syscall_user_r15;
    frame->rax = 0;

    child->frame = frame;
    child->state = PROCESS_READY;
    return child->pid;
}

static int wait_for_child(struct process *parent, int pid, int *status,
                          int options) {
    if (parent == NULL) {
        return -1;
    }

    for (;;) {
        struct process *child = NULL;
        if (pid > 0) {
            child = process_by_pid(pid);
            if (child == NULL || child->parent_pid != parent->pid) {
                return -1;
            }
            if (child->state == PROCESS_EXITED) {
                if (status != NULL) {
                    *status = (int)child->exit_code;
                }
                process_reap(child);
                return pid;
            }
        } else {
            bool has_child = false;
            for (size_t i = 0; i < PROCESS_MAX; i++) {
                struct process *candidate = process_at(i);
                if (candidate == NULL || candidate->state == PROCESS_FREE
                 || candidate->parent_pid != parent->pid) {
                    continue;
                }
                has_child = true;
                if (candidate->state == PROCESS_EXITED) {
                    if (status != NULL) {
                        *status = (int)candidate->exit_code;
                    }
                    int child_pid = candidate->pid;
                    process_reap(candidate);
                    return child_pid;
                }
            }
            if (!has_child) {
                return -1;
            }
        }

        if ((options & TINKER_WAIT_NOHANG) != 0) {
            return 0;
        }

        parent->wait_pid = pid;
        parent->state = PROCESS_WAITING;
        scheduler_yield();
    }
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

    if (syscall_deferred_stack_free != 0) {
        kfree((void *)(uintptr_t)syscall_deferred_stack_free);
        syscall_deferred_stack_free = 0;
    }

    struct process *process = scheduler_current();

    switch (number) {
        case SYS_WRITE:
            return (uint64_t)write_descriptor(process, fd_entry(process, arg1),
                                              (const void *)arg2, arg3);
        case SYS_READ:
            return (uint64_t)read_descriptor(process, fd_entry(process, arg1),
                                             (void *)arg2, arg3);
        case SYS_OPEN:
            return (uint64_t)open_file(process, (const char *)arg1, arg2);
        case SYS_CLOSE:
            return (uint64_t)close_file(process, arg1);
        case SYS_PIPE: {
            if (process == NULL || arg1 == 0) {
                return (uint64_t)-1;
            }
            int pipe_id = pipe_alloc();
            if (pipe_id < 0) {
                return (uint64_t)-1;
            }
            int read_fd = fd_alloc(process, 3);
            if (read_fd < 0) {
                pipe_drop_ref(pipe_id, 0);
                pipe_drop_ref(pipe_id, 1);
                return (uint64_t)-1;
            }
            struct process_file *read_file_desc = &process->files[read_fd];
            memset(read_file_desc, 0, sizeof(*read_file_desc));
            read_file_desc->kind = PROCESS_FILE_PIPE_READ;
            read_file_desc->pipe_id = pipe_id;
            pipe_add_ref(pipe_id, 0);

            int write_fd = fd_alloc(process, 3);
            if (write_fd < 0) {
                memset(read_file_desc, 0, sizeof(*read_file_desc));
                pipe_drop_ref(pipe_id, 0);
                pipe_drop_ref(pipe_id, 1);
                return (uint64_t)-1;
            }
            struct process_file *write_file_desc = &process->files[write_fd];
            memset(write_file_desc, 0, sizeof(*write_file_desc));
            write_file_desc->kind = PROCESS_FILE_PIPE_WRITE;
            write_file_desc->pipe_id = pipe_id;
            pipe_add_ref(pipe_id, 1);

            int *user_fds = (int *)(uintptr_t)arg1;
            user_fds[0] = read_fd;
            user_fds[1] = write_fd;
            return 0;
        }
        case SYS_DUP2: {
            if (process == NULL || arg2 >= PROCESS_MAX_FILES) {
                return (uint64_t)-1;
            }
            uint64_t oldfd = arg1;
            uint64_t newfd = arg2;
            struct process_file *src = fd_entry(process, oldfd);
            if (src == NULL) {
                return (uint64_t)-1;
            }
            if (oldfd == newfd) {
                return newfd;
            }
            struct process_file *dst = &process->files[newfd];
            if (dst->kind != PROCESS_FILE_FREE && fd_release(dst) < 0) {
                return (uint64_t)-1;
            }
            *dst = *src;
            dst->data = NULL;
            dst->dirty = false;
            if (src->kind == PROCESS_FILE_REGULAR && src->data != NULL
             && src->size > 0) {
                dst->data = kmalloc((size_t)src->size);
                if (dst->data == NULL) {
                    memset(dst, 0, sizeof(*dst));
                    return (uint64_t)-1;
                }
                memcpy(dst->data, src->data, (size_t)src->size);
            } else if (src->kind == PROCESS_FILE_PIPE_READ) {
                pipe_add_ref(src->pipe_id, 0);
            } else if (src->kind == PROCESS_FILE_PIPE_WRITE) {
                pipe_add_ref(src->pipe_id, 1);
            }
            return newfd;
        }
        case SYS_LSEEK:
            return (uint64_t)seek_file(process, arg1, (int64_t)arg2, arg3);
        case SYS_GETPID:
            return process != NULL ? (uint64_t)process->pid : 0;
        case SYS_YIELD:
            scheduler_yield();
            return 0;
        case SYS_SPAWN:
            return (uint64_t)elf_spawn((const char *)arg1,
                                       (const char *const *)arg2, arg3 != 0);
        case SYS_READDIR:
            return (uint64_t)read_directory((const char *)arg1, arg2,
                                            (struct tinker_dirent *)arg3);
        case SYS_GETPROC:
            return (uint64_t)read_process_info(arg1,
                                               (struct tinker_procinfo *)arg2);
        case SYS_MKDIR:
            return vfs_mkdir((const char *)arg1) ? 0 : (uint64_t)-1;
        case SYS_CREATE:
            return vfs_create((const char *)arg1) ? 0 : (uint64_t)-1;
        case SYS_REMOVE:
            return vfs_remove((const char *)arg1) ? 0 : (uint64_t)-1;
        case SYS_CLEAR:
            console_clear();
            return 0;
        case SYS_FORK:
            return (uint64_t)fork_process(process);
        case SYS_EXEC: {
            if (process == NULL) {
                return (uint64_t)-1;
            }
            uint64_t old_stack = process->kernel_stack_base;
            if (elf_exec(process, (const char *)arg1,
                         (const char *const *)arg2) < 0) {
                return (uint64_t)-1;
            }
            syscall_deferred_stack_free = old_stack;
            syscall_kernel_rsp = process->kernel_stack_top;
            gdt_set_kernel_stack(process->kernel_stack_top);
            syscall_switch_frame = (uint64_t)(uintptr_t)process->frame;
            return 0;
        }
        case SYS_WAITPID:
            return (uint64_t)wait_for_child(process, (int)arg1,
                                            (int *)arg2, (int)arg3);
        case SYS_GETPPID:
            return process != NULL ? (uint64_t)process->parent_pid : 0;
        case SYS_KILL: {
            int target_pid = (int)arg1;
            int sig = (int)arg2;
            if (sig == 0) {
                return process_by_pid(target_pid) != NULL ? 0 : (uint64_t)-1;
            }
            struct process *target = process_by_pid(target_pid);
            if (target == NULL || signal_raise(target, sig) < 0) {
                return (uint64_t)-1;
            }
            if (sig == SIGKILL || sig == SIGSTOP || sig == SIGCONT
             || target->state == PROCESS_WAITING) {
                scheduler_wake_signal(target->pid);
            }
            return 0;
        }
        case SYS_SIGNAL: {
            if (process == NULL) {
                return (uint64_t)-1;
            }
            return (uint64_t)signal_set_handler(process, (int)arg1, arg2);
        }
        case SYS_SIGRETURN: {
            if (process == NULL) {
                return (uint64_t)-1;
            }
            uint64_t sigframe_addr = syscall_user_rsp;
            if (signal_restore(process, sigframe_addr) < 0) {
                return (uint64_t)-1;
            }
            syscall_switch_frame = (uint64_t)(uintptr_t)&process->saved_signal_frame;
            return 0;
        }
        case SYS_POLL: {
            return (uint64_t)do_poll_syscall(process, arg1, arg2,
                                             (int64_t)arg3,
                                             (struct pollfd *)(uintptr_t)arg1);
        }
        case SYS_SELECT: {
            int nfds = (int)arg1;
            struct tinker_fd_set *readfds = (struct tinker_fd_set *)(uintptr_t)arg2;
            struct tinker_fd_set *writefds = (struct tinker_fd_set *)(uintptr_t)arg3;
            struct tinker_fd_set *exceptfds = (struct tinker_fd_set *)(uintptr_t)arg4;
            long timeout_ms = -1;
            if (arg5 != 0) {
                struct tinker_timeval *tv = (struct tinker_timeval *)(uintptr_t)arg5;
                timeout_ms = tv->tv_sec * 1000L + tv->tv_usec / 1000L;
            }
            return (uint64_t)do_select(process, nfds, readfds, writefds,
                                       exceptfds, timeout_ms);
        }
        case SYS_PAUSE: {
            if (process == NULL) {
                return (uint64_t)-1;
            }
            process->state = PROCESS_WAITING;
            process->wait_pipe = -1;
            scheduler_yield();
            return (uint64_t)-1;
        }
        case SYS_EXIT:
            if (arg1 != 0 && process != NULL && process->parent_pid == 0) {
                kprintf("\n[user exited with code %lu]\n",
                        (unsigned long)arg1);
            }
            syscall_exit_requested = 1;
            scheduler_request_exit(arg1);
            return 0;
        default:
            return (uint64_t)-1;
    }
}
