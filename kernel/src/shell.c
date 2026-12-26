#include "shell.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "ata.h"
#include "calendar.h"
#include "console.h"
#include "elf.h"
#include "gdt.h"
#include "heap.h"
#include "interrupts.h"
#include "io.h"
#include "keyboard.h"
#include "logo.h"
#include "panic.h"
#include "pmm.h"
#include "process.h"
#include "scheduler.h"
#include "serial.h"
#include "string.h"
#include "timer.h"
#include "tinkfs.h"
#include "tink.h"
#include "version.h"
#include "vfs.h"
#include "vmm.h"

#define MIB (1024ull * 1024ull)
#define SHELL_LINE_SIZE 256

static uint64_t hhdm_offset;
static struct boot_clock boot_clock;

static int read_character(void) {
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

static bool parse_pid(const char *text, int *result) {
    if (text == NULL || *text == '\0') {
        return false;
    }

    int value = 0;
    for (const char *p = text; *p != '\0'; p++) {
        if (*p < '0' || *p > '9') {
            return false;
        }
        value = value * 10 + (*p - '0');
    }
    *result = value;
    return true;
}

static char *next_argument(char **cursor) {
    char *p = *cursor;

    while (*p == ' ') {
        p++;
    }

    if (*p == '\0') {
        *cursor = p;
        return NULL;
    }

    char *argument = p;
    while (*p != '\0' && *p != ' ') {
        p++;
    }
    if (*p != '\0') {
        *p = '\0';
        p++;
    }

    *cursor = p;
    return argument;
}

static void tinkfs_command(const char *args) {
    while (*args == ' ') { args++; }
    char action[16];
    size_t i = 0;
    while (*args != '\0' && *args != ' ' && i + 1 < sizeof(action)) {
        action[i++] = *args++;
    }
    action[i] = '\0';
    while (*args == ' ') { args++; }
    char name[TINKFS_NAME_LEN];
    i = 0;
    const char *cursor = args;
    while (*cursor != '\0' && *cursor != ' ' && i + 1 < sizeof(name)) {
        name[i++] = *cursor++;
    }
    if (*cursor && *cursor != ' ') {
        kprintf("tinkfs: name too long\n");
        return;
    }
    name[i] = '\0';
    while (*cursor == ' ') { cursor++; }

    if (strcmp(action, "mount") == 0) {
        bool ok = tinkfs_mount(name[0] ? name : "/TINKFS.TFS");
        kprintf(ok ? "tinkfs: mounted\n" : "tinkfs: mount failed\n");
    } else if (!tinkfs_ready()) {
        kprintf("tinkfs: not mounted\n");
    } else if (strcmp(action, "format") == 0) {
        kprintf(tinkfs_format() ? "tinkfs: formatted\n" : "tinkfs: format failed\n");
    } else if (strcmp(action, "sync") == 0) {
        kprintf(tinkfs_sync() ? "tinkfs: synced\n" : "tinkfs: sync failed\n");
    } else if (strcmp(action, "list") == 0 || action[0] == '\0') {
        struct tinkfs_dirent entries[TINKFS_MAX_FILES];
        size_t count = tinkfs_list(entries, TINKFS_MAX_FILES);
        kprintf("TinkFS: %lu files\n", (unsigned long)count);
        for (size_t k = 0; k < count; k++) {
            kprintf("%lu %s\n", (unsigned long)entries[k].size, entries[k].name);
        }
    } else if (strcmp(action, "write") == 0) {
        if (name[0] == '\0') { kprintf("usage: tinkfs write NAME TEXT\n"); return; }
        bool ok = tinkfs_write(name, cursor, strlen(cursor));
        kprintf(ok ? "tinkfs: wrote %s\n" : "tinkfs: write failed\n", name);
    } else if (strcmp(action, "append") == 0) {
        bool ok = tinkfs_append(name, cursor, strlen(cursor));
        kprintf(ok ? "tinkfs: appended %s\n" : "tinkfs: append failed\n", name);
    } else if (strcmp(action, "cat") == 0) {
        void *data = NULL; uint64_t size = 0;
        if (name[0] == '\0' || !tinkfs_read(name, &data, &size)) {
            kprintf("tinkfs: no such file\n"); return;
        }
        for (uint64_t k = 0; k < size; k++) { kprintf("%c", ((char *)data)[k]); }
        if (size == 0 || ((char *)data)[size - 1] != '\n') { kprintf("\n"); }
        kfree(data);
    } else if (strcmp(action, "rename") == 0 || strcmp(action, "mv") == 0) {
        if (name[0] == '\0' || cursor[0] == '\0') { kprintf("usage: tinkfs rename OLD NEW\n"); return; }
        size_t nl = 0; char newname[TINKFS_NAME_LEN];
        const char *nc = cursor; while (*nc == ' ') nc++;
        while (*nc != '\0' && *nc != ' ' && nl + 1 < sizeof(newname)) { newname[nl++] = *nc++; }
        if (*nc && *nc != ' ') {
            kprintf("tinkfs: name too long\n");
            return;
        }
        newname[nl] = '\0';
        kprintf(tinkfs_rename(name, newname) ? "tinkfs: renamed\n" : "tinkfs: rename failed\n");
    } else if (strcmp(action, "rm") == 0) {
        kprintf(tinkfs_remove(name) ? "tinkfs: removed\n" : "tinkfs: rm failed\n");
    } else {
        kprintf("usage: tinkfs format|mount|sync|list|write NAME TEXT|append NAME TEXT|cat NAME|rename OLD NEW|rm NAME\n");
    }
}

static void reboot(void) {
    interrupts_disable();

    for (unsigned int i = 0; i < 100000; i++) {
        if ((inb(0x64) & 0x02) == 0) {
            break;
        }
        io_wait();
    }

    outb(0x64, 0xfe);
    hcf();
}

static void print_help(void) {
    kprintf("Commands:\n");
    kprintf("  help       this message\n");
    kprintf("  info       kernel and machine summary\n");
    kprintf("  mem        physical memory allocator statistics\n");
    kprintf("  memtest    allocate, test and free one page\n");
    kprintf("  disks      ATA drive information\n");
    kprintf("  readsect N read sector N (hex dump)\n");
    kprintf("  ls [PATH]  list directory\n");
    kprintf("  cat PATH   print file contents\n");
    kprintf("  mkdir P    create directory\n");
    kprintf("  touch P    create empty file\n");
    kprintf("  write P T  overwrite file with text T\n");
    kprintf("  append P T append text T to file\n");
    kprintf("  rm P       remove file or empty dir\n");
    kprintf("  cp S D     copy file S to D\n");
    kprintf("  tink list  list available packages\n");
    kprintf("  tink info N  package metadata\n");
    kprintf("  tink install N  install package\n");
    kprintf("  tink remove N  remove package\n");
    kprintf("  tink installed  list installed packages\n");
    kprintf("  run PATH       load and run an ELF64 executable\n");
    kprintf("  runbg PATH     start an ELF64 executable in background\n");
    kprintf("  user           start the user-space shell /bin/sh\n");
    kprintf("  ps             list processes\n");
    kprintf("  wait PID       wait for a process to exit\n");
    kprintf("  heap       kernel heap statistics\n");
    kprintf("  heaptest   exercise kmalloc/kfree\n");
    kprintf("  logo       draw the Tinker mascot\n");
    kprintf("  date       firmware time plus uptime\n");
    kprintf("  diag       check storage, memory and system timer\n");
    kprintf("  tinkfs     list files on /tinkfs (tinkfs sync saves changes)\n");
    kprintf("  uptime     time since boot\n");
    kprintf("  echo TEXT  print TEXT\n");
    kprintf("  clear      clear the screen\n");
    kprintf("  fault      trigger a CPU page fault (debug)\n");
    kprintf("  reboot     reset the machine\n");
    kprintf("  halt       stop the CPU\n");
}

static void print_memory(void) {
    uint64_t total = pmm_total_pages();
    uint64_t free_count = pmm_free_pages();

    kprintf("Physical memory (allocator covers the first 4096 MiB)\n");
    kprintf("  total: %lu MiB (%lu pages)\n",
            (unsigned long)(total * PMM_PAGE_SIZE / MIB),
            (unsigned long)total);
    kprintf("  free:  %lu MiB (%lu pages)\n",
            (unsigned long)(free_count * PMM_PAGE_SIZE / MIB),
            (unsigned long)free_count);
    kprintf("  used:  %lu MiB (%lu pages)\n",
            (unsigned long)((total - free_count) * PMM_PAGE_SIZE / MIB),
            (unsigned long)(total - free_count));
}

static void memory_test(void) {
    uint64_t physical = pmm_alloc_page();
    if (physical == 0) {
        kprintf("memtest: out of physical memory\n");
        return;
    }

    uint8_t *page = (uint8_t *)(uintptr_t)(hhdm_offset + physical);
    for (size_t i = 0; i < PMM_PAGE_SIZE; i++) {
        page[i] = (uint8_t)(0xa5u ^ (uint8_t)i);
    }

    for (size_t i = 0; i < PMM_PAGE_SIZE; i++) {
        if (page[i] != (uint8_t)(0xa5u ^ (uint8_t)i)) {
            kprintf("memtest: mismatch at offset %lu\n", (unsigned long)i);
            pmm_free_page(physical);
            return;
        }
    }

    pmm_free_page(physical);
    kprintf("memtest: page 0x%lx OK (HHDM 0x%lx), freed\n",
            (unsigned long)physical,
            (unsigned long)(hhdm_offset + physical));
}

static void print_heap(void) {
    uint64_t total = 0;
    uint64_t used = 0;
    uint64_t free = 0;
    uint64_t blocks = 0;

    heap_stats(&total, &used, &free, &blocks);

    kprintf("Kernel heap\n");
    kprintf("  base:   0x%lx\n", (unsigned long)vmm_heap_base());
    kprintf("  end:    0x%lx\n", (unsigned long)vmm_heap_end());
    kprintf("  total:  %lu KiB (%lu bytes)\n",
            (unsigned long)(total / 1024), (unsigned long)total);
    kprintf("  used:   %lu KiB (%lu bytes)\n",
            (unsigned long)(used / 1024), (unsigned long)used);
    kprintf("  free:   %lu KiB (%lu bytes)\n",
            (unsigned long)(free / 1024), (unsigned long)free);
    kprintf("  blocks: %lu\n", (unsigned long)blocks);
}

static void heap_test(void) {
    uint64_t used_before = 0;
    heap_stats(NULL, &used_before, NULL, NULL);

    void *a = kmalloc(64);
    void *b = kmalloc(1024);
    void *c = kmalloc(4096);

    if (a == NULL || b == NULL || c == NULL) {
        kprintf("heaptest: allocation failed\n");
        kfree(a);
        kfree(b);
        kfree(c);
        return;
    }

    memset(a, 0x11, 64);
    memset(b, 0x22, 1024);
    memset(c, 0x33, 4096);

    if (((unsigned char *)a)[0] != 0x11 ||
        ((unsigned char *)b)[1023] != 0x22 ||
        ((unsigned char *)c)[4095] != 0x33) {
        kprintf("heaptest: memory corruption\n");
        kfree(a);
        kfree(b);
        kfree(c);
        return;
    }

    kfree(b);
    kfree(a);
    kfree(c);

    uint64_t used_after = 0;
    heap_stats(NULL, &used_after, NULL, NULL);

    if (used_after != used_before) {
        kprintf("heaptest: expected %lu bytes in use, found %lu\n",
                (unsigned long)used_before, (unsigned long)used_after);
        return;
    }

    kprintf("heaptest: 3 allocations, writes and frees OK\n");
}

static void disks_command(void) {
    if (!ata_present()) {
        kprintf("disks: no ATA drive detected\n");
        return;
    }

    kprintf("ATA drive\n");
    kprintf("  model:   %s\n", ata_model());
    kprintf("  sectors: %lu (%lu MiB)\n",
            (unsigned long)ata_sector_count(),
            (unsigned long)(ata_sector_count() * ATA_SECTOR_SIZE / MIB));
}

static void read_sector_command(char *arguments) {
    char *value = next_argument(&arguments);
    if (value == NULL) {
        kprintf("usage: readsect LBA\n");
        return;
    }

    uint64_t lba = 0;
    for (char *p = value; *p != '\0'; p++) {
        uint8_t digit;
        if (*p >= '0' && *p <= '9') {
            digit = (uint8_t)(*p - '0');
        } else if (*p >= 'a' && *p <= 'f') {
            digit = (uint8_t)(*p - 'a' + 10);
        } else if (*p >= 'A' && *p <= 'F') {
            digit = (uint8_t)(*p - 'A' + 10);
        } else {
            kprintf("readsect: invalid LBA '%s'\n", value);
            return;
        }
        lba = lba * 16 + digit;
    }

    if (!ata_present()) {
        kprintf("readsect: no ATA drive detected\n");
        return;
    }

    uint8_t sector[ATA_SECTOR_SIZE];
    if (!ata_read_sectors(lba, 1, sector)) {
        kprintf("readsect: read failed for LBA %lu\n", (unsigned long)lba);
        return;
    }

    kprintf("sector %lu:\n", (unsigned long)lba);
    for (size_t offset = 0; offset < ATA_SECTOR_SIZE; offset += 16) {
        kprintf("  %lx  ", (unsigned long)offset);
        for (size_t i = 0; i < 16; i++) {
            kprintf("%x%x ", (unsigned int)(sector[offset + i] >> 4),
                    (unsigned int)(sector[offset + i] & 0x0f));
        }
        kprintf(" ");
        for (size_t i = 0; i < 16; i++) {
            unsigned char c = sector[offset + i];
            kprintf("%c", (c >= 32 && c < 127) ? c : '.');
        }
        kprintf("\n");
    }
}

static void mkdir_command(char *arguments) {
    char *path = next_argument(&arguments);
    if (path == NULL) {
        kprintf("usage: mkdir PATH\n");
        return;
    }
    if (vfs_mkdir(path)) {
        kprintf("mkdir: created %s\n", path);
    } else {
        kprintf("mkdir: failed %s\n", path);
    }
}

static void touch_command(char *arguments) {
    char *path = next_argument(&arguments);
    if (path == NULL) {
        kprintf("usage: touch PATH\n");
        return;
    }
    if (vfs_create(path)) {
        kprintf("touch: %s\n", path);
    } else {
        kprintf("touch: failed %s\n", path);
    }
}

static void write_command(char *arguments) {
    char *path = next_argument(&arguments);
    if (path == NULL) {
        kprintf("usage: write PATH TEXT\n");
        return;
    }
    
    
    while (*arguments == ' ') {
        arguments++;
    }
    if (vfs_write(path, arguments, strlen(arguments))) {
        kprintf("write: %s (%lu bytes)\n", path, (unsigned long)strlen(arguments));
    } else {
        kprintf("write: failed %s\n", path);
    }
}

static void append_command(char *arguments) {
    char *path = next_argument(&arguments);
    if (path == NULL) {
        kprintf("usage: append PATH TEXT\n");
        return;
    }
    while (*arguments == ' ') {
        arguments++;
    }
    if (vfs_append(path, arguments, strlen(arguments))) {
        kprintf("append: %s\n", path);
    } else {
        kprintf("append: failed %s\n", path);
    }
}

static void rm_command(char *arguments) {
    char *path = next_argument(&arguments);
    if (path == NULL) {
        kprintf("usage: rm PATH\n");
        return;
    }
    if (vfs_remove(path)) {
        kprintf("rm: %s\n", path);
    } else {
        kprintf("rm: failed %s\n", path);
    }
}

static void cp_command(char *arguments) {
    char *src = next_argument(&arguments);
    char *dst = next_argument(&arguments);
    if (src == NULL || dst == NULL) {
        kprintf("usage: cp SRC DST\n");
        return;
    }

    
    
    
    void *data = NULL;
    uint64_t size = 0;
    if (!vfs_read_file(src, &data, &size)) {
        kprintf("cp: cannot read %s\n", src);
        return;
    }
    if (vfs_write(dst, data, size)) {
        kprintf("cp: %s -> %s (%lu bytes)\n", src, dst, (unsigned long)size);
    } else {
        kprintf("cp: failed to write %s\n", dst);
    }
    kfree(data);
}

static void trigger_fault(void) {
    kprintf("fault: writing to an unmapped address to exercise the exception handler\n");
    
    volatile uintptr_t address = 0xffffffffb0000000ull;
    *(volatile unsigned long *)address = 0xdeadbeef;
    kprintf("fault: unreachable\n");
}

static void print_info(void) {
    kprintf("TinkerOS %s\n", TINKEROS_VERSION);
    kprintf("  kernel: higher-half x86_64, own UEFI boot path\n");
    kprintf("  uptime: %lu s (%lu ticks at %u Hz)\n",
            (unsigned long)timer_uptime_seconds(),
            (unsigned long)timer_ticks(),
            TIMER_HZ);
    kprintf("  HHDM:   0x%lx\n", (unsigned long)hhdm_offset);
    print_memory();
    kprintf("  user:   /bin/sh, /bin/core, /bin/forktest in ring 3\n");
    kprintf("  tink:   /REPO repository, manifests in /var/tink\n");
}

static void wait_command(char *arguments) {
    char *text = next_argument(&arguments);
    int pid = 0;
    if (text == NULL || !parse_pid(text, &pid)) {
        kprintf("usage: wait PID\n");
        return;
    }

    struct process *process = process_by_pid(pid);
    if (process == NULL || process->state == PROCESS_EXITED
     || process->state == PROCESS_FREE) {
        kprintf("wait: no running process %d\n", pid);
        return;
    }

    scheduler_wait_for(pid);
    scheduler_yield();
}

static void execute_command(char *line) {
    char *cursor = line;
    char *command = next_argument(&cursor);

    if (command == NULL) {
        return;
    }

    if (strcmp(command, "help") == 0) {
        print_help();
    } else if (strcmp(command, "info") == 0) {
        print_info();
    } else if (strcmp(command, "mem") == 0) {
        print_memory();
    } else if (strcmp(command, "memtest") == 0) {
        memory_test();
    } else if (strcmp(command, "disks") == 0) {
        disks_command();
    } else if (strcmp(command, "readsect") == 0) {
        read_sector_command(cursor);
    } else if (strcmp(command, "ls") == 0) {
        vfs_list(cursor);
    } else if (strcmp(command, "cat") == 0) {
        char *path = next_argument(&cursor);
        vfs_cat(path);
    } else if (strcmp(command, "mkdir") == 0) {
        mkdir_command(cursor);
    } else if (strcmp(command, "touch") == 0) {
        touch_command(cursor);
    } else if (strcmp(command, "write") == 0) {
        write_command(cursor);
    } else if (strcmp(command, "append") == 0) {
        append_command(cursor);
    } else if (strcmp(command, "rm") == 0) {
        rm_command(cursor);
    } else if (strcmp(command, "cp") == 0) {
        cp_command(cursor);
    } else if (strcmp(command, "run") == 0) {
        char *path = next_argument(&cursor);
        elf_run(path);
    } else if (strcmp(command, "runbg") == 0) {
        char *path = next_argument(&cursor);
        elf_run_bg(path);
    } else if (strcmp(command, "user") == 0
            || strcmp(command, "sh") == 0) {
        elf_run("/bin/sh");
    } else if (strcmp(command, "ps") == 0) {
        scheduler_dump();
    } else if (strcmp(command, "wait") == 0) {
        wait_command(cursor);
    } else if (strcmp(command, "tink") == 0) {
        char *sub = next_argument(&cursor);
        if (sub == NULL || strcmp(sub, "list") == 0) {
            tink_list();
        } else if (strcmp(sub, "info") == 0) {
            tink_info(next_argument(&cursor));
        } else if (strcmp(sub, "install") == 0) {
            tink_install(next_argument(&cursor));
        } else if (strcmp(sub, "remove") == 0) {
            tink_remove(next_argument(&cursor));
        } else if (strcmp(sub, "installed") == 0) {
            tink_installed();
        } else {
            kprintf("tink: unknown subcommand '%s'\n", sub);
        }
    } else if (strcmp(command, "heap") == 0) {
        print_heap();
    } else if (strcmp(command, "heaptest") == 0) {
        heap_test();
    } else if (strcmp(command, "logo") == 0) {
        logo_draw();
    } else if (strcmp(command, "date") == 0) {
        char text[20];
        if (calendar_format(boot_clock, timer_uptime_seconds(), text)) {
            kprintf("%s (firmware clock)\n", text);
        } else {
            kprintf("date: firmware clock unavailable\n");
        }
    } else if (strcmp(command, "diag") == 0) {
        uint64_t total, used, free, count;
        heap_stats(&total, &used, &free, &count);
        kprintf("TinkerOS %s | kernel diagnostics\n", TINKEROS_VERSION);
        kprintf("PIT: %lu ticks at %u Hz\n", (unsigned long)timer_ticks(), TIMER_HZ);
        kprintf("RAM: %lu MiB free, heap: %lu of %lu KiB used\n",
                (unsigned long)(pmm_free_pages() * PMM_PAGE_SIZE / MIB),
                (unsigned long)(used / 1024), (unsigned long)(total / 1024));
        kprintf("ATA: %s | FAT32: %s | TinkFS: %s\n",
                ata_present() ? "online" : "missing",
                vfs_ready() ? "mounted" : "offline",
                tinkfs_ready() ? "mounted" : "offline");
    } else if (strcmp(command, "uptime") == 0) {
        kprintf("up %lu s (%lu ticks)\n",
                (unsigned long)timer_uptime_seconds(),
                (unsigned long)timer_ticks());
    } else if (strcmp(command, "echo") == 0) {
        kprintf("%s\n", cursor);
    } else if (strcmp(command, "clear") == 0) {
        console_clear();
    } else if (strcmp(command, "fault") == 0) {
        trigger_fault();
    } else if (strcmp(command, "tinkfs") == 0 || strcmp(command, "tfs") == 0) {
        tinkfs_command(cursor);
    } else if (strcmp(command, "reboot") == 0) {
        kprintf("rebooting...\n");
        reboot();
    } else if (strcmp(command, "halt") == 0
            || strcmp(command, "poweroff") == 0) {
        kprintf("system halted\n");
        hcf();
    } else {
        kprintf("tinksh: command not found: %s\n", command);
    }
}

void shell_init(const struct boot_info *info) {
    hhdm_offset = info->hhdm_offset;
    boot_clock = info->clock;
}

void shell_run(void) {
    char line[SHELL_LINE_SIZE];

    kprintf("TinkerOS interactive shell. Type 'help' for commands.\n");

    for (;;) {
        kprintf("tinker@tinkeros:/# ");

        size_t length = 0;
        for (;;) {
            int character = read_character();

            if (character == '\r') {
                continue;
            }

            if (character == '\n') {
                kprintf("\n");
                line[length] = '\0';
                break;
            }

            if (character == '\b' || character == 127) {
                if (length > 0) {
                    length--;
                    kprintf("\b \b");
                }
                continue;
            }

            if (character >= 32 && character < 127
             && length + 1 < sizeof(line)) {
                line[length++] = (char)character;
                kprintf("%c", (char)character);
            }
        }

        execute_command(line);
    }
}
