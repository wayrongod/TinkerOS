#include "cpu.h"

#include <stddef.h>
#include <stdint.h>

#include "string.h"

static char vendor[13];
static char brand[49];

static void cpuid(uint32_t leaf, uint32_t subleaf,
                  uint32_t *eax, uint32_t *ebx, uint32_t *ecx, uint32_t *edx) {
    __asm__ volatile("cpuid"
                     : "=a"(*eax), "=b"(*ebx), "=c"(*ecx), "=d"(*edx)
                     : "a"(leaf), "c"(subleaf));
}

void cpu_init(void) {
    uint32_t eax, ebx, ecx, edx;

    cpuid(0, 0, &eax, &ebx, &ecx, &edx);
    memcpy(vendor + 0, &ebx, 4);
    memcpy(vendor + 4, &edx, 4);
    memcpy(vendor + 8, &ecx, 4);
    vendor[12] = '\0';

    brand[0] = '\0';
    cpuid(0x80000000u, 0, &eax, &ebx, &ecx, &edx);
    if (eax >= 0x80000004u) {
        for (uint32_t i = 0; i < 3; i++) {
            cpuid(0x80000002u + i, 0, &eax, &ebx, &ecx, &edx);
            memcpy(brand + i * 16 + 0, &eax, 4);
            memcpy(brand + i * 16 + 4, &ebx, 4);
            memcpy(brand + i * 16 + 8, &ecx, 4);
            memcpy(brand + i * 16 + 12, &edx, 4);
        }
        brand[48] = '\0';

        char *start = brand;
        while (*start == ' ') {
            start++;
        }
        if (start != brand) {
            memmove(brand, start, strlen(start) + 1);
        }

        size_t length = strlen(brand);
        while (length > 0 && brand[length - 1] == ' ') {
            brand[--length] = '\0';
        }
    }

    if (brand[0] == '\0') {
        memcpy(brand, "unknown", 8);
    }
}

const char *cpu_vendor(void) {
    return vendor;
}

const char *cpu_brand(void) {
    return brand;
}
