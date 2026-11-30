#ifndef TINKEROS_ATA_H
#define TINKEROS_ATA_H

#include <stdbool.h>
#include <stdint.h>

#define ATA_SECTOR_SIZE 512ULL

bool ata_init(void);
bool ata_present(void);
uint64_t ata_sector_count(void);
const char *ata_model(void);

bool ata_read_sectors(uint64_t lba, uint32_t count, void *buffer);
bool ata_write_sectors(uint64_t lba, uint32_t count, const void *buffer);

#endif
