#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "ata.h"
#include "console.h"
#include "gpt.h"

static const uint8_t esp_type_guid[16] = {
    0x28, 0x73, 0x2a, 0xc1, 0x1f, 0xf8, 0xd2, 0x11,
    0xba, 0x4b, 0x00, 0xa0, 0xc9, 0x3e, 0xc9, 0x3b
};

bool gpt_find_esp(uint64_t *start_lba, uint64_t *size_lba) {
    if (start_lba == NULL || size_lba == NULL || !ata_present()) {
        return false;
    }

    uint8_t sector[ATA_SECTOR_SIZE];
    if (!ata_read_sectors(1, 1, sector)) {
        return false;
    }

    if (memcmp(sector, "EFI PART", 8) != 0) {
        return false;
    }

    uint64_t entry_lba = *(uint64_t *)(sector + 72);
    uint32_t num_entries = *(uint32_t *)(sector + 80);
    uint32_t entry_size = *(uint32_t *)(sector + 84);
    if (entry_size < 128) {
        entry_size = 128;
    }

    for (uint32_t i = 0; i < num_entries; i++) {
        uint64_t entry_sector = entry_lba + (i * entry_size) / ATA_SECTOR_SIZE;
        uint32_t offset = (i * entry_size) % ATA_SECTOR_SIZE;

        if (offset == 0) {
            if (!ata_read_sectors(entry_sector, 1, sector)) {
                return false;
            }
        }

        uint8_t *entry = sector + offset;
        if (memcmp(entry, esp_type_guid, 16) != 0) {
            continue;
        }

        *start_lba = *(uint64_t *)(entry + 32);
        uint64_t last = *(uint64_t *)(entry + 40);
        if (!*start_lba || last < *start_lba || last >= ata_sector_count()) return false;
        *size_lba = last - *start_lba + 1;
        return true;
    }

    return false;
}
