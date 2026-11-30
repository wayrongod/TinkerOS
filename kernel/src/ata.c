#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "ata.h"
#include "console.h"
#include "io.h"
#include "timer.h"

#define ATA_PRIMARY_DATA 0x1F0
#define ATA_PRIMARY_ERROR 0x1F1
#define ATA_PRIMARY_SECTOR_COUNT 0x1F2
#define ATA_PRIMARY_LBA_LOW 0x1F3
#define ATA_PRIMARY_LBA_MID 0x1F4
#define ATA_PRIMARY_LBA_HIGH 0x1F5
#define ATA_PRIMARY_DRIVE 0x1F6
#define ATA_PRIMARY_STATUS 0x1F7
#define ATA_PRIMARY_COMMAND 0x1F7
#define ATA_PRIMARY_CONTROL 0x3F6

#define ATA_STATUS_BSY 0x80
#define ATA_STATUS_DRDY 0x40
#define ATA_STATUS_DRQ 0x08
#define ATA_STATUS_ERR 0x01

#define ATA_CMD_IDENTIFY 0xEC
#define ATA_CMD_READ_SECTORS 0x20
#define ATA_CMD_WRITE_SECTORS 0x30
#define ATA_CMD_FLUSH_CACHE 0xE7

static bool ata_available;
static uint64_t ata_sectors;
static char ata_model_name[41];

static void ata_delay(void) {
    for (int i = 0; i < 4; i++) {
        (void)inb(ATA_PRIMARY_CONTROL);
    }
}

static uint8_t ata_status(void) {
    return inb(ATA_PRIMARY_STATUS);
}

static bool ata_wait_bsy(void) {
    uint64_t deadline = timer_ticks() + 1000;
    while ((ata_status() & ATA_STATUS_BSY) != 0) {
        if (timer_ticks() > deadline) {
            return false;
        }
        __asm__ volatile("pause");
    }
    return true;
}

static bool ata_wait_drq(void) {
    uint64_t deadline = timer_ticks() + 1000;
    for (;;) {
        uint8_t status = ata_status();
        if (status & ATA_STATUS_ERR) {
            return false;
        }
        if (status & ATA_STATUS_DRQ) {
            return true;
        }
        if (timer_ticks() > deadline) {
            return false;
        }
        __asm__ volatile("pause");
    }
}

static void ata_select_drive(void) {
    outb(ATA_PRIMARY_DRIVE, 0xE0); /* master, LBA */
    ata_delay();
}

static void ata_setup_lba(uint64_t lba, uint32_t count) {
    outb(ATA_PRIMARY_SECTOR_COUNT, (uint8_t)(count & 0xFF));
    outb(ATA_PRIMARY_LBA_LOW, (uint8_t)(lba & 0xFF));
    outb(ATA_PRIMARY_LBA_MID, (uint8_t)((lba >> 8) & 0xFF));
    outb(ATA_PRIMARY_LBA_HIGH, (uint8_t)((lba >> 16) & 0xFF));
    outb(ATA_PRIMARY_DRIVE, (uint8_t)(0xE0 | ((lba >> 24) & 0x0F)));
    ata_delay();
}

bool ata_init(void) {
    ata_available = false;
    ata_sectors = 0;
    memset(ata_model_name, 0, sizeof(ata_model_name));

    ata_select_drive();
    ata_delay();

    outb(ATA_PRIMARY_COMMAND, ATA_CMD_IDENTIFY);
    ata_delay();

    uint8_t status = ata_status();
    if (status == 0) {
        return false; /* no drive */
    }

    if (!ata_wait_bsy()) {
        return false;
    }
    if (ata_status() & ATA_STATUS_ERR) {
        return false; /* not ATA (maybe ATAPI) */
    }
    if (!ata_wait_drq()) {
        return false;
    }

    uint16_t identify[256];
    for (int i = 0; i < 256; i++) {
        identify[i] = inw(ATA_PRIMARY_DATA);
    }

    /* Model string: words 27..46, bytes swapped. */
    for (int i = 0; i < 20; i++) {
        uint16_t word = identify[27 + i];
        ata_model_name[i * 2] = (char)(word >> 8);
        ata_model_name[i * 2 + 1] = (char)(word & 0xFF);
    }
    ata_model_name[40] = '\0';
    /* trim trailing spaces */
    for (int i = 39; i >= 0 && ata_model_name[i] == ' '; i--) {
        ata_model_name[i] = '\0';
    }

    uint32_t sectors28 = (uint32_t)identify[60] | ((uint32_t)identify[61] << 16);
    uint64_t sectors48 = (uint64_t)identify[100] |
                          ((uint64_t)identify[101] << 16) |
                          ((uint64_t)identify[102] << 32) |
                          ((uint64_t)identify[103] << 48);

    if (sectors48 != 0) {
        ata_sectors = sectors48;
    } else {
        ata_sectors = sectors28;
    }

    ata_available = (ata_sectors != 0);
    return ata_available;
}

bool ata_present(void) {
    return ata_available;
}

uint64_t ata_sector_count(void) {
    return ata_sectors;
}

const char *ata_model(void) {
    return ata_model_name;
}

bool ata_read_sectors(uint64_t lba, uint32_t count, void *buffer) {
    if (!ata_available || count == 0 || buffer == NULL) {
        return false;
    }
    if (lba + count > ata_sectors) {
        return false;
    }

    uint16_t *words = (uint16_t *)buffer;

    for (uint32_t sector = 0; sector < count; sector++) {
        if (!ata_wait_bsy()) {
            return false;
        }
        ata_setup_lba(lba + sector, 1);
        outb(ATA_PRIMARY_COMMAND, ATA_CMD_READ_SECTORS);
        ata_delay();
        if (!ata_wait_drq()) {
            return false;
        }
        for (int i = 0; i < 256; i++) {
            words[sector * 256 + i] = inw(ATA_PRIMARY_DATA);
        }
        if (!ata_wait_bsy()) {
            return false;
        }
    }

    return true;
}

bool ata_write_sectors(uint64_t lba, uint32_t count, const void *buffer) {
    if (!ata_available || count == 0 || buffer == NULL) {
        return false;
    }
    if (lba + count > ata_sectors) {
        return false;
    }

    const uint16_t *words = (const uint16_t *)buffer;

    for (uint32_t sector = 0; sector < count; sector++) {
        if (!ata_wait_bsy()) {
            return false;
        }
        ata_setup_lba(lba + sector, 1);
        outb(ATA_PRIMARY_COMMAND, ATA_CMD_WRITE_SECTORS);
        ata_delay();
        if (!ata_wait_drq()) {
            return false;
        }
        for (int i = 0; i < 256; i++) {
            outw(ATA_PRIMARY_DATA, words[sector * 256 + i]);
        }
        if (!ata_wait_bsy()) {
            return false;
        }
    }

    /* Flush the write cache. */
    outb(ATA_PRIMARY_COMMAND, ATA_CMD_FLUSH_CACHE);
    ata_delay();
    return ata_wait_bsy();
}