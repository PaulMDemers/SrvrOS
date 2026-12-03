#include <srvros/acpi.h>
#include <srvros/arch.h>
#include <srvros/bcm4331_probe.h>
#include <srvros/bcm57765_probe.h>
#include <srvros/console.h>
#include <srvros/pmm.h>
#include <srvros/sha256.h>
#include <srvros/timer.h>
#include <stddef.h>
#include <stdint.h>
#include "io.h"

extern int memcmp(const void *, const void *, size_t);

static uint64_t read_le(const uint8_t *bytes, unsigned count) {
    uint64_t value = 0;
    for (unsigned i = 0; i < count; i++) value |= (uint64_t)bytes[i] << (i * 8);
    return value;
}

static bool qemu_s5(const uint8_t *dsdt, uint32_t length) {
    /* QEMU's root Name(_S5, Package(4) {Zero, Zero, Zero, Zero}). */
    static const uint8_t package[] = {0x08, '_','S','5','_', 0x12, 6, 4, 0, 0, 0, 0};
    if (memcmp(dsdt + 10, "BOCHS ", 6)) return false;
    for (uint32_t i = 36; i + sizeof package <= length; i++)
        if (!memcmp(dsdt + i, package, sizeof package)) return true;
    return false;
}

static uint16_t s5_control(uint16_t *type) {
    const struct acpi_table_info *fadt = NULL, *dsdt = NULL;
    for (uint64_t i = 0; i < acpi_table_count(); i++) {
        const struct acpi_table_info *entry = acpi_table_at(i);
        if (!memcmp(entry->signature, "FACP", 4)) fadt = entry;
        if (!memcmp(entry->signature, "DSDT", 4)) dsdt = entry;
    }
    if (!fadt || fadt->length < 116 || !dsdt || dsdt->length < 36) return 0;
    const uint8_t *fixed = pmm_phys_to_virt(fadt->physical_address);
    const uint8_t *aml = pmm_phys_to_virt(dsdt->physical_address);
    uint64_t port = read_le(fixed + 64, 4);
    if (fixed[89] != 2 || read_le(fixed + 68, 4) || (read_le(fixed + 112, 4) & (1u << 20))) return 0;
    if (fadt->length >= 184 && read_le(fixed + 176, 8) &&
        (fixed[172] != 1 || fixed[173] != 16 || fixed[174] || fixed[175] > 2 ||
         read_le(fixed + 176, 8) != port)) return 0;
    if (fadt->length >= 196 && read_le(fixed + 188, 8)) return 0;

    if (port == 0x604 && !memcmp(fixed + 10, "BOCHS ", 6) && qemu_s5(aml, dsdt->length)) {
        *type = 0;
        return (uint16_t)port;
    }
    if (port == 0x404 && !memcmp(fixed + 10, "APPLE ", 6) && dsdt->length == 0x6f12) {
        /* MacBookPro8,1 firmware with literal \_S5 sleep type 7. */
        static const uint8_t expected[] = {
            0x96,0x6c,0x85,0x02,0xe3,0xec,0xd0,0x34,0xb2,0x88,0x08,0x51,0x96,0xaa,0x64,0xe8,
            0x31,0x60,0xa4,0x53,0x6e,0xbb,0x5b,0xbe,0x54,0x50,0x02,0xf6,0x59,0xbb,0x9a,0x30,
        };
        uint8_t digest[sizeof expected];
        sha256_digest(aml, dsdt->length, digest);
        if (!memcmp(digest, expected, sizeof expected)) {
            *type = 7;
            return (uint16_t)port;
        }
    }
    return 0;
}

bool arch_poweroff_available(void) {
    uint16_t type;
    return s5_control(&type) != 0;
}

void arch_poweroff(void) {
    uint16_t type, port = s5_control(&type);
    if (!port) {
        console_write("poweroff: ACPI S5 is unavailable\n");
        return;
    }
    console_printf("poweroff: ACPI S5 port=%x type=%u\n", (uint64_t)port, (uint64_t)type);
    console_sync();
    uint64_t flags;
    __asm__ volatile ("pushfq; popq %0; cli" : "=r"(flags) : : "memory");
    bool wired = bcm57765_wired_fence(), wifi = bcm4331_desktop_fence();
    if (wired && wifi) {
        /* Preserve SCI_EN; replace only SLP_TYP and SLP_EN. */
        uint16_t control = (inw(port) & ~0x3c00u) | (type << 10);
        outw(port, control);
        outw(port, control | (1u << 13));
        timer_delay_us(1000000);
    }
    if (flags & (1ull << 9)) __asm__ volatile ("sti" : : : "memory");
    console_write(wired && wifi ? "poweroff: firmware did not power off the machine\n" :
        "poweroff: network DMA retirement unverified\n");
}
