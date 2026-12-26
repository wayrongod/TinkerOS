#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "console.h"
#include "ata.h"
#include "cpu.h"
#include "fb.h"
#include "gdt.h"
#include "interrupts.h"
#include "logo.h"
#include "panic.h"
#include "heap.h"
#include "pmm.h"
#include "pipe.h"
#include "scheduler.h"
#include "serial.h"
#include "syscall.h"
#include "vmm.h"
#include "shell.h"
#include "timer.h"
#include "tinkeros/boot_info.h"
#include "version.h"
#include "vfs.h"

#define MIB (1024ull * 1024ull)

static const char *firmware_name(uint32_t type) {
    switch (type) {
        case BOOT_FIRMWARE_BIOS:
            return "x86 BIOS";
        case BOOT_FIRMWARE_EFI32:
            return "EFI32";
        case BOOT_FIRMWARE_EFI64:
            return "EFI64";
        default:
            return "unknown";
    }
}

static const char *memmap_type_name(uint32_t type) {
    switch (type) {
        case BOOT_MEMORY_USABLE:
            return "usable";
        case BOOT_MEMORY_RESERVED:
            return "reserved";
        case BOOT_MEMORY_ACPI_RECLAIMABLE:
            return "ACPI reclaimable";
        case BOOT_MEMORY_ACPI_NVS:
            return "ACPI NVS";
        case BOOT_MEMORY_BAD:
            return "bad memory";
        case BOOT_MEMORY_BOOTLOADER:
            return "bootloader";
        case BOOT_MEMORY_KERNEL:
            return "kernel";
        case BOOT_MEMORY_FRAMEBUFFER:
            return "framebuffer";
        case BOOT_MEMORY_RESERVED_MAPPED:
            return "reserved (mapped)";
        default:
            return "unknown";
    }
}

static void print_memory_map(const struct boot_info *info) {
    uint64_t totals[9] = {0};
    uint32_t count = info->memory_map_count;
    if (count > TINKEROS_MAX_MEMMAP) {
        count = TINKEROS_MAX_MEMMAP;
    }

    
    uint64_t ram_top = 0;
    for (uint32_t i = 0; i < count; i++) {
        const struct boot_memory_entry *entry = &info->memory_map[i];
        uint64_t end = entry->base + entry->length;
        if (entry->type == BOOT_MEMORY_USABLE
         && end > entry->base
         && end > ram_top) {
            ram_top = end;
        }
    }

    for (uint32_t i = 0; i < count; i++) {
        const struct boot_memory_entry *entry = &info->memory_map[i];
        if (entry->type >= 9) {
            continue;
        }

        uint64_t start = entry->base;
        uint64_t end = entry->base + entry->length;
        if (end < start) {
            continue;
        }
        if (start > ram_top) {
            continue;
        }
        if (end > ram_top) {
            end = ram_top;
        }
        totals[entry->type] += end - start;
    }

    kprintf("Memory map: %u regions, %lu MiB usable RAM\n",
            (unsigned int)count,
            (unsigned long)((totals[BOOT_MEMORY_USABLE] + MIB - 1) / MIB));

    for (uint32_t type = 0; type < 9; type++) {
        if (totals[type] == 0) {
            continue;
        }
        kprintf("  %s: %lu MiB\n",
                memmap_type_name(type),
                (unsigned long)((totals[type] + MIB - 1) / MIB));
    }
}

static void print_banner(void) {
    logo_draw();
    kprintf("\n");
    kprintf("  TinkerOS %s - a small x86_64 operating system\n", TINKEROS_VERSION);
    kprintf("  ==================================================\n");
    kprintf("\n");
}

void kmain(struct boot_info *info) {
    serial_init();

    if (info == NULL || info->magic != TINKEROS_BOOT_MAGIC) {
        panic("The bootloader did not provide a valid boot_info structure.");
    }
    if (info->version != TINKEROS_BOOT_VERSION || info->header_size != sizeof(*info)) {
        panic("Unsupported boot_info version.");
    }

    console_init(info);
    cpu_init();
    gdt_init();
    pmm_init(info);
    vmm_init(info);
    heap_init(info);
    pipe_init();
    scheduler_init(info->boot_stack_top);
    interrupts_init();
    syscall_init();

    print_banner();

    kprintf("Bootloader : %s %s\n",
            info->loader_name[0] != '\0' ? info->loader_name : "unknown",
            info->loader_version);

    kprintf("Firmware   : %s\n", firmware_name(info->firmware));
    kprintf("CPU vendor : %s\n", cpu_vendor());
    kprintf("CPU model  : %s\n", cpu_brand());

    if (fb_ready()) {
        kprintf("Display    : %lux%lu framebuffer\n",
                (unsigned long)fb_width(),
                (unsigned long)fb_height());
    } else {
        kprintf("Display    : no usable framebuffer (serial only)\n");
    }

    kprintf("HHDM base  : 0x%lx\n", (unsigned long)info->hhdm_offset);
    kprintf("Kernel     : virtual 0x%lx, physical 0x%lx, %lu KiB\n",
            (unsigned long)info->kernel_virtual_base,
            (unsigned long)info->kernel_physical_base,
            (unsigned long)(info->kernel_size / 1024));
    if (info->rsdp_address != 0) {
        kprintf("ACPI RSDP  : 0x%lx\n", (unsigned long)info->rsdp_address);
    } else {
        kprintf("ACPI RSDP  : not found\n");
    }

    print_memory_map(info);

    kprintf("Interrupts : GDT, TSS, IDT, PIC, PIT %u Hz, PS/2 keyboard\n",
            TIMER_HZ);
    kprintf("Scheduler  : preemptive round-robin, per-process page tables\n");
    kprintf("Memory     : physical allocator online, %lu MiB free\n",
            (unsigned long)(pmm_free_pages() * PMM_PAGE_SIZE / MIB));
    kprintf("Heap       : 0x%lx - 0x%lx (%lu MiB)\n",
            (unsigned long)vmm_heap_base(),
            (unsigned long)vmm_heap_end(),
            (unsigned long)((vmm_heap_end() - vmm_heap_base()) / MIB));
    kprintf("\n");

    interrupts_enable();

    if (ata_init()) {
        kprintf("Disk       : ATA, %lu sectors (%lu MiB), model '%s'\n",
                (unsigned long)ata_sector_count(),
                (unsigned long)(ata_sector_count() * ATA_SECTOR_SIZE / MIB),
                ata_model());
    } else {
        kprintf("Disk       : no ATA drive detected\n");
    }

    vfs_init();
    kprintf("\n");

    shell_init(info);
    shell_run();
}
