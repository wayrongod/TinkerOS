#include "loader.h"


static EFI_GUID loaded_image_guid = {
    0x5b1b31a1, 0x9562, 0x11d2,
    { 0x8e, 0x3f, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b }
};
static EFI_GUID simple_file_system_guid = {
    0x964e5b22, 0x6459, 0x11d2,
    { 0x8e, 0x39, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b }
};
static EFI_GUID file_info_guid = {
    0x09576e92, 0x6d3f, 0x11d2,
    { 0x8e, 0x39, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b }
};
static EFI_GUID graphics_output_guid = {
    0x9042a9de, 0x23dc, 0x4a38,
    { 0x96, 0xfb, 0x7a, 0xde, 0xd0, 0x80, 0x51, 0x6a }
};
static EFI_GUID acpi_20_table_guid = {
    0x8868e871, 0xe4f1, 0x11d3,
    { 0xbc, 0x22, 0x00, 0x80, 0xc7, 0x3c, 0x88, 0x81 }
};

struct loader_state loader;

static uint8_t memory_map_buffer[128 * 1024] __attribute__((aligned(16)));
static int framebuffer_valid;
static uint64_t framebuffer_physical;
static uint64_t framebuffer_size;

static void outb(uint16_t port, uint8_t value) {
    __asm__ volatile("outb %0, %1" : : "a"(value), "d"(port));
}

static uint8_t inb(uint16_t port) {
    uint8_t value;
    __asm__ volatile("inb %1, %0" : "=a"(value) : "d"(port));
    return value;
}

void serial_init(void) {
    outb(0x3F8 + 1, 0x00);
    outb(0x3F8 + 3, 0x80);
    outb(0x3F8 + 0, 0x03);
    outb(0x3F8 + 1, 0x00);
    outb(0x3F8 + 3, 0x03);
    outb(0x3F8 + 2, 0xC7);
    outb(0x3F8 + 4, 0x0B);
}

void serial_putc(char c) {
    if (c == '\n') {
        serial_putc('\r');
    }

    for (unsigned int spins = 0; spins < 100000; spins++) {
        if ((inb(0x3F8 + 5) & 0x20) != 0) {
            outb(0x3F8, (uint8_t)c);
            return;
        }
    }
}

void serial_write(const char *s) {
    while (*s != '\0') {
        serial_putc(*s++);
    }
}

static void screen_write(const char *s) {
    if (loader.st == 0 || loader.st->ConOut == 0
     || loader.st->ConOut->OutputString == 0) {
        return;
    }

    CHAR16 buffer[128];
    size_t used = 0;

    while (*s != '\0') {
        if (*s == '\n') {
            buffer[used++] = L'\r';
        }
        buffer[used++] = (CHAR16)(unsigned char)*s++;

        if (used >= 126) {
            buffer[used] = 0;
            loader.st->ConOut->OutputString(loader.st->ConOut, buffer);
            used = 0;
        }
    }

    if (used != 0) {
        buffer[used] = 0;
        loader.st->ConOut->OutputString(loader.st->ConOut, buffer);
    }
}

void loader_log(const char *s) {
    serial_write(s);
}

void loader_log_dec(uint64_t value) {
    char buffer[21];
    size_t index = sizeof(buffer) - 1;
    buffer[index] = '\0';

    if (value == 0) {
        buffer[--index] = '0';
    } else {
        while (value != 0) {
            buffer[--index] = (char)('0' + value % 10);
            value /= 10;
        }
    }

    loader_log(&buffer[index]);
}

void loader_log_hex(uint64_t value) {
    static const char digits[] = "0123456789abcdef";
    char buffer[19];

    buffer[0] = '0';
    buffer[1] = 'x';
    for (int i = 0; i < 16; i++) {
        buffer[2 + i] = digits[(value >> ((15 - i) * 4)) & 0xf];
    }
    buffer[18] = '\0';
    loader_log(buffer);
}

void loader_fail(const char *message) {
    loader_log("\nerror: ");
    loader_log(message);
    loader_log("\nTinkerOS loader halted.\n");

    screen_write("\nTinkerOS loader error: ");
    screen_write(message);
    screen_write("\nThe system is halted.\n");

    for (;;) {
        __asm__ volatile("cli; hlt");
    }
}

static uint64_t align_up(uint64_t value, uint64_t alignment) {
    return (value + alignment - 1) & ~(alignment - 1);
}

void *loader_alloc_pages(UINTN pages, EFI_PHYSICAL_ADDRESS *physical) {
    EFI_PHYSICAL_ADDRESS address = 0x100000000ULL;
    EFI_STATUS status = loader.bs->AllocatePages(
        AllocateMaxAddress, EfiLoaderData, pages, &address);

    if (EFI_ERROR(status)) {
        address = 0;
        status = loader.bs->AllocatePages(
            AllocateAnyPages, EfiLoaderData, pages, &address);
    }

    if (EFI_ERROR(status)) {
        loader_fail("out of memory");
    }

    uint64_t end = address + pages * PAGE_SIZE;
    if (end > ((uint64_t)TINKEROS_MAX_PHYS_GB << 30)) {
        loader_fail("allocation outside early direct map");
    }

    if (physical != 0) {
        *physical = address;
    }
    return (void *)(uintptr_t)address;
}

void *loader_alloc_pool(UINTN size) {
    void *buffer = 0;
    EFI_STATUS status = loader.bs->AllocatePool(EfiLoaderData, size, &buffer);
    if (EFI_ERROR(status) || buffer == 0) {
        loader_fail("out of pool memory");
    }
    return buffer;
}

static void copy_string(char *destination, size_t capacity, const char *source) {
    size_t i = 0;
    while (i + 1 < capacity && source[i] != '\0') {
        destination[i] = source[i];
        i++;
    }
    destination[i] = '\0';
}

static EFI_FILE_PROTOCOL *open_kernel_file(void) {
    void *interface = 0;
    EFI_STATUS status = loader.bs->HandleProtocol(
        loader.image, &loaded_image_guid, &interface);

    if (EFI_ERROR(status) || interface == 0) {
        loader_fail("loaded image protocol unavailable");
    }

    loader.loaded_image = (EFI_LOADED_IMAGE_PROTOCOL *)interface;

    interface = 0;
    status = loader.bs->HandleProtocol(
        loader.loaded_image->DeviceHandle, &simple_file_system_guid, &interface);
    if (EFI_ERROR(status) || interface == 0) {
        loader_fail("simple file system protocol unavailable");
    }

    EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *fs =
        (EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *)interface;
    EFI_FILE_PROTOCOL *root = 0;
    status = fs->OpenVolume(fs, &root);
    if (EFI_ERROR(status) || root == 0) {
        loader_fail("cannot open EFI system partition");
    }

    static CHAR16 path[] = {
        '\\', 'E', 'F', 'I', '\\', 'T', 'I', 'N', 'K', 'E', 'R', 'O', 'S',
        '\\', 'K', 'E', 'R', 'N', 'E', 'L', '.', 'E', 'L', 'F', 0
    };

    EFI_FILE_PROTOCOL *file = 0;
    status = root->Open(root, &file, path, EFI_FILE_MODE_READ, 0);
    root->Close(root);

    if (EFI_ERROR(status) || file == 0) {
        loader_fail("cannot open \\EFI\\TINKEROS\\KERNEL.ELF");
    }

    return file;
}

static uint8_t *read_kernel_file(EFI_FILE_PROTOCOL *file, uint64_t *size_out) {
    uint8_t info_buffer[1024];
    UINTN info_size = sizeof(info_buffer);
    EFI_FILE_INFO *info = (EFI_FILE_INFO *)info_buffer;

    EFI_STATUS status = file->GetInfo(
        file, &file_info_guid, &info_size, info_buffer);
    if (EFI_ERROR(status)) {
        file->Close(file);
        loader_fail("cannot query kernel file size");
    }

    uint64_t size = info->FileSize;
    if (size == 0 || size > 64ULL * 1024 * 1024) {
        file->Close(file);
        loader_fail("kernel file size is not sane");
    }

    uint8_t *buffer = (uint8_t *)loader_alloc_pool((UINTN)size);
    UINTN read_size = (UINTN)size;
    status = file->Read(file, &read_size, buffer);
    file->Close(file);

    if (EFI_ERROR(status) || read_size != size) {
        loader_fail("cannot read kernel file");
    }

    *size_out = size;
    return buffer;
}

static void set_mask(uint32_t mask, uint8_t *size, uint8_t *shift) {
    if (mask == 0) {
        *size = 0;
        *shift = 0;
        return;
    }

    *shift = (uint8_t)__builtin_ctz(mask);
    uint8_t bits = 0;
    while (mask != 0) {
        bits++;
        mask &= mask - 1;
    }
    *size = bits;
}

static UINT32 find_gop_mode(
    EFI_GRAPHICS_OUTPUT_PROTOCOL *gop,
    UINT32 width,
    UINT32 height) {
    UINT32 max_mode = gop->Mode != 0 ? gop->Mode->MaxMode : 0;

    for (UINT32 mode = 0; mode < max_mode; mode++) {
        UINTN size = 0;
        EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *info = 0;
        EFI_STATUS status = gop->QueryMode(gop, mode, &size, &info);

        if (EFI_ERROR(status) || info == 0) {
            continue;
        }

        if (info->HorizontalResolution == width
         && info->VerticalResolution == height
         && info->PixelFormat != PixelBltOnly) {
            return mode;
        }
    }

    return 0xffffffffu;
}

static void setup_framebuffer(struct boot_framebuffer *fb) {
    memset(fb, 0, sizeof(*fb));

    void *interface = 0;
    EFI_STATUS status = loader.bs->LocateProtocol(
        &graphics_output_guid, 0, &interface);
    if (EFI_ERROR(status) || interface == 0) {
        loader_log("GOP: not available\n");
        return;
    }

    EFI_GRAPHICS_OUTPUT_PROTOCOL *gop =
        (EFI_GRAPHICS_OUTPUT_PROTOCOL *)interface;

    static const UINT32 wanted[][2] = {
        { 1280, 800 },
        { 1024, 768 },
        { 800, 600 }
    };

    for (size_t i = 0; i < sizeof(wanted) / sizeof(wanted[0]); i++) {
        UINT32 mode = find_gop_mode(gop, wanted[i][0], wanted[i][1]);
        if (mode != 0xffffffffu) {
            status = gop->SetMode(gop, mode);
            if (!EFI_ERROR(status)) {
                break;
            }
        }
    }

    if (gop->Mode == 0 || gop->Mode->Info == 0
     || gop->Mode->FrameBufferBase == 0
     || gop->Mode->FrameBufferSize == 0) {
        loader_log("GOP: no linear framebuffer\n");
        return;
    }

    EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *info = gop->Mode->Info;
    if (info->HorizontalResolution == 0 || info->VerticalResolution == 0
     || info->PixelsPerScanLine == 0
     || info->PixelFormat == PixelBltOnly
     || info->PixelFormat == PixelFormatMax) {
        loader_log("GOP: unsupported mode\n");
        return;
    }

    uint64_t base = gop->Mode->FrameBufferBase;
    uint64_t size = gop->Mode->FrameBufferSize;
    if (base + size > ((uint64_t)TINKEROS_MAX_PHYS_GB << 30)) {
        loader_log("GOP: framebuffer above early direct map\n");
        return;
    }

    fb->address = TINKEROS_HHDM_BASE + base;
    fb->width = info->HorizontalResolution;
    fb->height = info->VerticalResolution;
    fb->pitch = (uint64_t)info->PixelsPerScanLine * 4;
    fb->bpp = 32;
    fb->memory_model = 1;

    switch (info->PixelFormat) {
        case PixelRedGreenBlueReserved8BitPerColor:
            fb->red_mask_size = 8;
            fb->red_mask_shift = 0;
            fb->green_mask_size = 8;
            fb->green_mask_shift = 8;
            fb->blue_mask_size = 8;
            fb->blue_mask_shift = 16;
            break;

        case PixelBlueGreenRedReserved8BitPerColor:
            fb->red_mask_size = 8;
            fb->red_mask_shift = 16;
            fb->green_mask_size = 8;
            fb->green_mask_shift = 8;
            fb->blue_mask_size = 8;
            fb->blue_mask_shift = 0;
            break;

        case PixelBitMask:
            set_mask(info->PixelInformation.RedMask,
                     &fb->red_mask_size, &fb->red_mask_shift);
            set_mask(info->PixelInformation.GreenMask,
                     &fb->green_mask_size, &fb->green_mask_shift);
            set_mask(info->PixelInformation.BlueMask,
                     &fb->blue_mask_size, &fb->blue_mask_shift);
            break;

        default:
            loader_log("GOP: unsupported pixel format\n");
            return;
    }

    framebuffer_physical = base;
    framebuffer_size = size;
    framebuffer_valid = 1;

    loader_log("GOP: ");
    loader_log_dec(fb->width);
    loader_log("x");
    loader_log_dec(fb->height);
    loader_log("\n");
}

typedef struct {
    uint8_t ident[16];
    uint16_t type;
    uint16_t machine;
    uint32_t version;
    uint64_t entry;
    uint64_t phoff;
    uint64_t shoff;
    uint32_t flags;
    uint16_t ehsize;
    uint16_t phentsize;
    uint16_t phnum;
    uint16_t shentsize;
    uint16_t shnum;
    uint16_t shstrndx;
} Elf64_Ehdr;

typedef struct {
    uint32_t type;
    uint32_t flags;
    uint64_t offset;
    uint64_t vaddr;
    uint64_t paddr;
    uint64_t filesz;
    uint64_t memsz;
    uint64_t align;
} Elf64_Phdr;

#define ELF_PT_LOAD 1
#define ELF_ET_EXEC 2
#define ELF_EM_X86_64 62

static void load_kernel(const uint8_t *file, uint64_t file_size, struct boot_info *bi) {
    if (file_size < sizeof(Elf64_Ehdr)) {
        loader_fail("kernel file is too small");
    }

    const Elf64_Ehdr *header = (const Elf64_Ehdr *)file;
    if (header->ident[0] != 0x7f || header->ident[1] != 'E'
     || header->ident[2] != 'L' || header->ident[3] != 'F'
     || header->ident[4] != 2 || header->ident[5] != 1) {
        loader_fail("kernel is not a 64-bit little-endian ELF");
    }
    if (header->type != ELF_ET_EXEC || header->machine != ELF_EM_X86_64) {
        loader_fail("kernel is not an x86_64 executable");
    }
    if (header->phentsize < sizeof(Elf64_Phdr)
     || header->phoff > file_size
     || (uint64_t)header->phnum * header->phentsize
            > file_size - header->phoff) {
        loader_fail("kernel ELF program headers are invalid");
    }

    uint64_t min_vaddr = ~0ULL;
    uint64_t max_vaddr = 0;

    for (uint16_t i = 0; i < header->phnum; i++) {
        const Elf64_Phdr *ph = (const Elf64_Phdr *)(
            file + header->phoff + (uint64_t)i * header->phentsize);

        if (ph->type != ELF_PT_LOAD || ph->memsz == 0) {
            continue;
        }
        if (ph->filesz > ph->memsz
         || ph->offset > file_size
         || ph->filesz > file_size - ph->offset
         || ph->vaddr + ph->memsz < ph->vaddr) {
            loader_fail("kernel ELF segment is invalid");
        }

        if (ph->vaddr < min_vaddr) {
            min_vaddr = ph->vaddr;
        }
        if (ph->vaddr + ph->memsz > max_vaddr) {
            max_vaddr = ph->vaddr + ph->memsz;
        }
    }

    if (min_vaddr == ~0ULL || max_vaddr <= min_vaddr) {
        loader_fail("kernel has no loadable segments");
    }
    if (max_vaddr > ~0ULL - (HUGE_PAGE_SIZE - 1)) {
        loader_fail("kernel virtual range overflows");
    }

    uint64_t map_start = min_vaddr & ~(HUGE_PAGE_SIZE - 1);
    uint64_t map_end = align_up(max_vaddr, HUGE_PAGE_SIZE);
    uint64_t map_size = map_end - map_start;

    uint64_t pages = (map_size + HUGE_PAGE_SIZE + PAGE_SIZE - 1) / PAGE_SIZE;
    EFI_PHYSICAL_ADDRESS physical = 0;
    loader_alloc_pages((UINTN)pages, &physical);

    uint64_t physical_base = align_up(physical, HUGE_PAGE_SIZE);
    if (physical_base + map_size > physical + pages * PAGE_SIZE) {
        loader_fail("kernel allocation alignment failed");
    }

    memset((void *)(uintptr_t)physical_base, 0, (size_t)map_size);

    for (uint16_t i = 0; i < header->phnum; i++) {
        const Elf64_Phdr *ph = (const Elf64_Phdr *)(
            file + header->phoff + (uint64_t)i * header->phentsize);

        if (ph->type != ELF_PT_LOAD || ph->memsz == 0) {
            continue;
        }

        uint64_t offset = ph->vaddr - map_start;
        if (offset + ph->memsz > map_size) {
            loader_fail("kernel segment is outside mapped range");
        }

        memcpy((void *)(uintptr_t)(physical_base + offset),
               file + ph->offset, (size_t)ph->filesz);
    }

    if (header->entry < map_start || header->entry >= map_end) {
        loader_fail("kernel entry point is outside mapped range");
    }

    bi->kernel_entry = header->entry;
    bi->kernel_physical_base = physical_base;
    bi->kernel_virtual_base = map_start;
    bi->kernel_size = map_size;

    loader_log("kernel: ");
    loader_log_hex(header->entry);
    loader_log(" -> ");
    loader_log_hex(physical_base);
    loader_log("\n");
}

static uint32_t map_memory_type(uint32_t type) {
    switch (type) {
        case EfiConventionalMemory:
            return BOOT_MEMORY_USABLE;
        case EfiLoaderCode:
        case EfiLoaderData:
            return BOOT_MEMORY_BOOTLOADER;
        case EfiBootServicesCode:
        case EfiBootServicesData:
            return BOOT_MEMORY_USABLE;
        case EfiACPIReclaimMemory:
            return BOOT_MEMORY_ACPI_RECLAIMABLE;
        case EfiACPIMemoryNVS:
            return BOOT_MEMORY_ACPI_NVS;
        case EfiUnusableMemory:
            return BOOT_MEMORY_BAD;
        case EfiMemoryMappedIO:
        case EfiMemoryMappedIOPortSpace:
            return BOOT_MEMORY_RESERVED_MAPPED;
        default:
            return BOOT_MEMORY_RESERVED;
    }
}

static void fill_memory_map(struct boot_info *bi) {
    UINTN size = sizeof(memory_map_buffer);
    UINTN descriptor_size = 0;
    UINT32 descriptor_version = 0;

    EFI_STATUS status = loader.bs->GetMemoryMap(
        &size,
        (EFI_MEMORY_DESCRIPTOR *)memory_map_buffer,
        &loader.memory_map_key,
        &descriptor_size,
        &descriptor_version);

    if (status == EFI_BUFFER_TOO_SMALL) {
        loader_fail("UEFI memory map is too large");
    }
    if (EFI_ERROR(status)) {
        loader_fail("GetMemoryMap failed");
    }
    if (descriptor_size < sizeof(EFI_MEMORY_DESCRIPTOR)
     || descriptor_version != 1) {
        loader_fail("unsupported UEFI memory map format");
    }

    bi->memory_map_count = 0;

    for (UINTN offset = 0; offset < size; offset += descriptor_size) {
        if (bi->memory_map_count >= TINKEROS_MAX_MEMMAP) {
            break;
        }

        EFI_MEMORY_DESCRIPTOR *descriptor =
            (EFI_MEMORY_DESCRIPTOR *)(memory_map_buffer + offset);

        uint64_t base = descriptor->PhysicalStart;
        uint64_t length = descriptor->NumberOfPages * PAGE_SIZE;
        if (length == 0 || base + length < base) {
            continue;
        }

        uint32_t type = map_memory_type(descriptor->Type);

        if (bi->kernel_size != 0
         && base < bi->kernel_physical_base + bi->kernel_size
         && base + length > bi->kernel_physical_base) {
            type = BOOT_MEMORY_KERNEL;
        }
        if (framebuffer_valid
         && base < framebuffer_physical + framebuffer_size
         && base + length > framebuffer_physical) {
            type = BOOT_MEMORY_FRAMEBUFFER;
        }

        struct boot_memory_entry *entry =
            &bi->memory_map[bi->memory_map_count++];
        entry->base = base;
        entry->length = length;
        entry->type = type;
        entry->reserved = 0;
    }
}

static void leave_boot_services(struct boot_info *bi) {
    for (int attempt = 0; attempt < 16; attempt++) {
        fill_memory_map(bi);

        EFI_STATUS status = loader.bs->ExitBootServices(
            loader.image, loader.memory_map_key);
        if (!EFI_ERROR(status)) {
            return;
        }
        if (status != EFI_INVALID_PARAMETER) {
            loader_fail("ExitBootServices failed");
        }
    }

    loader_fail("ExitBootServices kept rejecting the memory map");
}

typedef struct {
    EFI_GUID VendorGuid;
    void *VendorTable;
} EFI_CONFIGURATION_TABLE;

static uint64_t find_rsdp(void) {
    if (loader.st == 0 || loader.st->ConfigurationTable == 0) {
        return 0;
    }

    const EFI_CONFIGURATION_TABLE *tables =
        (const EFI_CONFIGURATION_TABLE *)loader.st->ConfigurationTable;

    for (UINTN i = 0; i < loader.st->NumberOfTableEntries; i++) {
        const EFI_GUID *guid = &tables[i].VendorGuid;
        if (guid->Data1 == acpi_20_table_guid.Data1
         && guid->Data2 == acpi_20_table_guid.Data2
         && guid->Data3 == acpi_20_table_guid.Data3
         && memcmp(guid->Data4, acpi_20_table_guid.Data4, 8) == 0) {
            return (uint64_t)(uintptr_t)tables[i].VendorTable;
        }
    }

    return 0;
}

EFI_STATUS EFIAPI efi_main(EFI_HANDLE image, EFI_SYSTEM_TABLE *st) {
    loader.image = image;
    loader.st = st;
    loader.bs = st != 0 ? st->BootServices : 0;

    serial_init();
    loader_log("\nTinkerOS UEFI loader " LOADER_VERSION "\n");

    if (loader.bs == 0) {
        return EFI_LOAD_ERROR;
    }

    loader.bs->SetWatchdogTimer(0, 0, 0, 0);

    loader_log("opening kernel file\n");
    EFI_FILE_PROTOCOL *file = open_kernel_file();
    uint64_t kernel_file_size = 0;
    uint8_t *kernel_file = read_kernel_file(file, &kernel_file_size);

    EFI_PHYSICAL_ADDRESS boot_info_physical = 0;
    struct boot_info *boot_info =
        (struct boot_info *)loader_alloc_pages(2, &boot_info_physical);
    memset(boot_info, 0, 2 * PAGE_SIZE);

    setup_framebuffer(&boot_info->framebuffer);
    boot_info->framebuffer_present = framebuffer_valid ? 1 : 0;

    load_kernel(kernel_file, kernel_file_size, boot_info);
    loader.bs->FreePool(kernel_file);

    EFI_PHYSICAL_ADDRESS stack_physical = 0;
    loader_alloc_pages(16, &stack_physical);

    uint64_t page_tables_used = 0;
    uint64_t pml4 = loader_build_page_tables(
        boot_info->kernel_physical_base,
        boot_info->kernel_virtual_base,
        boot_info->kernel_size,
        framebuffer_valid ? framebuffer_physical : 0,
        framebuffer_valid ? framebuffer_size : 0,
        &page_tables_used);

    boot_info->magic = TINKEROS_BOOT_MAGIC;
    boot_info->version = TINKEROS_BOOT_VERSION;
    boot_info->header_size = sizeof(struct boot_info);
    boot_info->boot_stack_top =
        (stack_physical + 16 * PAGE_SIZE) & ~((uint64_t)0xF);
    boot_info->firmware = BOOT_FIRMWARE_EFI64;
    boot_info->hhdm_offset = TINKEROS_HHDM_BASE;
    boot_info->rsdp_address = find_rsdp();

    if (loader.loaded_image != 0) {
        boot_info->loader_physical_base = loader.loaded_image->ImageBase;
        boot_info->loader_size = loader.loaded_image->ImageSize;
    }

    copy_string(boot_info->loader_name,
                sizeof(boot_info->loader_name), LOADER_NAME);
    copy_string(boot_info->loader_version,
                sizeof(boot_info->loader_version), LOADER_VERSION);

    loader_log("page tables: ");
    loader_log_dec(page_tables_used);
    loader_log(" pages\n");
    loader_log("leaving UEFI boot services\n");

    EFI_TIME now;
    if (st->RuntimeServices && st->RuntimeServices->GetTime &&
        st->RuntimeServices->GetTime(&now, NULL) == EFI_SUCCESS) {
        boot_info->clock = (struct boot_clock){
            now.Year, now.Month, now.Day, now.Hour, now.Minute, now.Second
        };
    }
    leave_boot_services(boot_info);

    
    uint64_t boot_info_virtual = TINKEROS_HHDM_BASE + boot_info_physical;
    uint64_t stack_top = (stack_physical + 16 * PAGE_SIZE) & ~0xFULL;

    __asm__ volatile("cli" : : : "memory");
    jump_to_kernel(boot_info_virtual, boot_info->kernel_entry, pml4, stack_top);

    return EFI_SUCCESS;
}
