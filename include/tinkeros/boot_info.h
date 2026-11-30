#ifndef TINKEROS_BOOT_INFO_H
#define TINKEROS_BOOT_INFO_H

#include <stdint.h>

/*
 * Interface between the TinkerOS UEFI loader and the kernel.
 * This header is shared by both; it is the only contract between them.
 */

#define TINKEROS_BOOT_MAGIC   0x534f52454b4e4954ULL /* "TINKEROS" */
#define TINKEROS_BOOT_VERSION 1u

#define TINKEROS_HHDM_BASE    0xffff800000000000ULL
#define TINKEROS_MAX_MEMMAP   256u
#define TINKEROS_MAX_PHYS_GB  64u

enum boot_firmware {
    BOOT_FIRMWARE_UNKNOWN = 0,
    BOOT_FIRMWARE_BIOS = 1,
    BOOT_FIRMWARE_EFI32 = 2,
    BOOT_FIRMWARE_EFI64 = 3,
};

enum boot_memory_type {
    BOOT_MEMORY_USABLE = 0,
    BOOT_MEMORY_RESERVED = 1,
    BOOT_MEMORY_ACPI_RECLAIMABLE = 2,
    BOOT_MEMORY_ACPI_NVS = 3,
    BOOT_MEMORY_BAD = 4,
    BOOT_MEMORY_BOOTLOADER = 5,
    BOOT_MEMORY_KERNEL = 6,
    BOOT_MEMORY_FRAMEBUFFER = 7,
    BOOT_MEMORY_RESERVED_MAPPED = 8,
};

struct boot_memory_entry {
    uint64_t base;
    uint64_t length;
    uint32_t type;
    uint32_t reserved;
};

struct boot_framebuffer {
    uint64_t address;
    uint64_t width;
    uint64_t height;
    uint64_t pitch;
    uint16_t bpp;
    uint8_t memory_model;
    uint8_t red_mask_size;
    uint8_t red_mask_shift;
    uint8_t green_mask_size;
    uint8_t green_mask_shift;
    uint8_t blue_mask_size;
    uint8_t blue_mask_shift;
    uint8_t reserved[5];
};

struct boot_info {
    uint64_t magic;
    uint32_t version;
    uint32_t header_size;
    uint32_t memory_map_count;
    uint32_t framebuffer_present;
    uint32_t firmware;
    uint32_t reserved0;

    uint64_t hhdm_offset;
    uint64_t rsdp_address;

    uint64_t kernel_entry;
    uint64_t kernel_physical_base;
    uint64_t kernel_virtual_base;
    uint64_t kernel_size;

    uint64_t loader_physical_base;
    uint64_t loader_size;

    struct boot_framebuffer framebuffer;

    char loader_name[32];
    char loader_version[16];

    struct boot_memory_entry memory_map[TINKEROS_MAX_MEMMAP];
};

#endif
