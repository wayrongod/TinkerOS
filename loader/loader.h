#ifndef TINKEROS_LOADER_LOADER_H
#define TINKEROS_LOADER_LOADER_H

#include <stdint.h>
#include <stddef.h>

#include "tinkeros/boot_info.h"
#include "efi.h"

#define LOADER_NAME "TinkerOS UEFI"

/* Supplied by the Makefile from the top-level VERSION file. */
#ifndef LOADER_VERSION
#define LOADER_VERSION "dev"
#endif

#define PAGE_SIZE      0x1000ULL
#define HUGE_PAGE_SIZE 0x200000ULL

#define PTE_PRESENT 0x001ULL
#define PTE_WRITE   0x002ULL
#define PTE_USER    0x004ULL
#define PTE_PWT     0x008ULL
#define PTE_PCD     0x010ULL
#define PTE_ACCESSED 0x020ULL
#define PTE_DIRTY   0x040ULL
#define PTE_HUGE    0x080ULL
#define PTE_GLOBAL  0x100ULL
#define PTE_NX      (1ULL << 63)

#define PTE_ADDRESS_MASK 0x000ffffffffff000ULL

struct loader_state {
    EFI_HANDLE image;
    EFI_SYSTEM_TABLE *st;
    EFI_BOOT_SERVICES *bs;
    EFI_LOADED_IMAGE_PROTOCOL *loaded_image;
    UINTN memory_map_key;
};

extern struct loader_state loader;

void *memset(void *destination, int value, size_t count);
void *memcpy(void *destination, const void *source, size_t count);
int memcmp(const void *left, const void *right, size_t count);
size_t strlen(const char *string);

void serial_init(void);
void serial_putc(char c);
void serial_write(const char *s);
void loader_log(const char *s);
void loader_log_dec(uint64_t value);
void loader_log_hex(uint64_t value);
void loader_fail(const char *message) __attribute__((noreturn));

void *loader_alloc_pages(UINTN pages, EFI_PHYSICAL_ADDRESS *physical);
void *loader_alloc_pool(UINTN size);

uint64_t loader_build_page_tables(
    uint64_t kernel_physical_base,
    uint64_t kernel_virtual_base,
    uint64_t kernel_size,
    uint64_t framebuffer_physical,
    uint64_t framebuffer_size,
    uint64_t *page_tables_used);

void jump_to_kernel(
    uint64_t boot_info,
    uint64_t entry,
    uint64_t pml4,
    uint64_t stack_top) __attribute__((noreturn));

#endif
