#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "console.h"
#include "elf.h"
#include "fat32.h"
#include "gdt.h"
#include "heap.h"
#include "keyboard.h"
#include "process.h"
#include "scheduler.h"
#include "serial.h"
#include "syscall.h"
#include "vfs.h"

extern void syscall_entry(void);

uint64_t syscall_kernel_rsp;
uint64_t syscall_exit_requested;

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

static struct process_file *file_by_fd(struct process *process, uint64_t fd) {
    if (process == NULL || fd < 3 || fd >= 3 + PROCESS_MAX_FILES) {
        return NULL;
    }

    struct process_file *file = &process->files[fd - 3];
    return file->used ? file : NULL;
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

    for (uint64_t i = 0; i < PROCESS_MAX_FILES; i++) {
        struct process_file *file = &process->files[i];
        if (file->used) {
            continue;
        }

        memset(file, 0, sizeof(*file));
        file->used = true;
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
        return (int)(i + 3);
    }

    kfree(data);
    return -1;
}

static int close_file(struct process *process, uint64_t fd) {
    struct process_file *file = file_by_fd(process, fd);
    if (file == NULL) {
        return -1;
    }

    int result = 0;
    if (file->writable && file->dirty) {
        if (!vfs_write(file->path, file->data, file->size)) {
            result = -1;
        }
    }

    kfree(file->data);
    memset(file, 0, sizeof(*file));
    return result;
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
    struct process_file *file = file_by_fd(process, fd);
    if (file == NULL) {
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

    struct process *process = scheduler_current();

    switch (number) {
        case SYS_WRITE: {
            if (arg1 == 1 || arg1 == 2) {
                const char *buffer = (const char *)arg2;
                if (buffer == NULL) {
                    return (uint64_t)-1;
                }
                for (uint64_t i = 0; i < arg3; i++) {
                    console_putc(buffer[i]);
                }
                return arg3;
            }
            return (uint64_t)write_file(process, file_by_fd(process, arg1),
                                        (const void *)arg2, arg3);
        }
        case SYS_READ: {
            if (arg1 == 0) {
                char *buffer = (char *)arg2;
                if (buffer == NULL || arg3 == 0) {
                    return 0;
                }
                buffer[0] = (char)console_getchar();
                return 1;
            }
            return (uint64_t)read_file(process, file_by_fd(process, arg1),
                                       (void *)arg2, arg3);
        }
        case SYS_OPEN:
            return (uint64_t)open_file(process, (const char *)arg1, arg2);
        case SYS_CLOSE:
            return (uint64_t)close_file(process, arg1);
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
        case SYS_EXIT:
            if (arg1 != 0) {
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
