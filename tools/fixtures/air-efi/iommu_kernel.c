#include <limine.h>
#include <srvros/air_efi_peer.h>
#include <stdbool.h>
#include <stdint.h>

extern volatile uint64_t limine_base_revision[];
extern volatile struct limine_hhdm_request hhdm_request;
extern volatile struct limine_memmap_request memmap_request;
#ifdef SRVROS_AIR_KEEP_BOOT_IOMMU
extern volatile struct limine_x86_64_keep_iommu_request air_keep_boot_iommu;
#endif

__attribute__((used, section(".limine_requests")))
static volatile struct limine_efi_system_table_request efi = {.id = LIMINE_EFI_SYSTEM_TABLE_REQUEST_ID};

struct efi_config_entry {
    uint64_t guid_low, guid_high, address;
};

struct efi_system_table {
    uint64_t signature;
    uint8_t header_and_services[96];
    uint64_t count, config;
};

static void debug_byte(char byte)
{
    __asm__ volatile("outb %0, $0xe9" :: "a"(byte));
}

static void report(const char *message)
{
    for (; *message; ++message)
        debug_byte(*message);
}

static const void *mapped(uint64_t address, uint64_t length, uint64_t type)
{
    const struct limine_memmap_response *map = memmap_request.response;
    const struct limine_hhdm_response *direct = hhdm_request.response;
    if (!address || !map || !direct || address > UINT64_MAX - direct->offset) return 0;
    for (uint64_t index = 0; index < map->entry_count; ++index) {
        const struct limine_memmap_entry *entry = map->entries[index];
        if (entry->type != type || address < entry->base) continue;
        const uint64_t offset = address - entry->base;
        if (offset <= entry->length && length <= entry->length - offset)
            return (const void *)(uintptr_t)(address + direct->offset);
    }
    return 0;
}

static const struct air_efi_peer_prepared *read_prepared(void)
{
    const struct limine_efi_system_table_response *system = efi.response;
    const struct limine_hhdm_response *direct = hhdm_request.response;
    const uint64_t address = system ? (uintptr_t)system->address : 0;
    if (!direct || address < direct->offset) return 0;
    const struct efi_system_table *table = mapped(address - direct->offset, sizeof(*table), LIMINE_MEMMAP_RESERVED_MAPPED);
    if (!table || table->signature != 0x5453595320494249ull || !table->count || table->count > 1024) return 0;
    const struct efi_config_entry *entries = mapped(table->config, table->count * sizeof(*entries), LIMINE_MEMMAP_RESERVED_MAPPED);
    if (!entries) return 0;
    const struct air_efi_peer_prepared *record = 0;
    const uint64_t table_bytes = 4096u * AIR_EFI_PEER_TABLE_PAGES;
    for (uint64_t index = 0; index < table->count; ++index) {
        const struct efi_config_entry *entry = &entries[index];
        if (entry->guid_low != AIR_EFI_PEER_GUID_LOW || entry->guid_high != AIR_EFI_PEER_GUID_HIGH) continue;
        if (record || entry->address < table_bytes || (entry->address & 4095u)) return 0;
        const uint64_t root = entry->address - table_bytes;
        const uint64_t *words = mapped(root, table_bytes + 4096, LIMINE_MEMMAP_ACPI_NVS);
        if (!words || root > AIR_EFI_PEER_TABLE_LIMIT - table_bytes - 4096) return 0;
        record = (const void *)(words + table_bytes / sizeof(*words));
        for (unsigned byte = 0; byte < sizeof(record->tag); ++byte)
            if (record->tag[byte] != AIR_EFI_PEER_PREPARED_TAG[byte]) return 0;
        if (record->root != root || !record->digest || record->original_backing != 0x8c001000 ||
            !record->used || record->used > AIR_EFI_PEER_TABLE_PAGES || record->reserved != AIR_EFI_PEER_TABLE_PAGES + 1 ||
            record->previous.unit || record->previous.root || record->previous.irta) return 0;
        uint64_t digest = 14695981039346656037ull;
        for (uint64_t word = 0; word < table_bytes / sizeof(*words); ++word)
            digest = (digest ^ words[word]) * 1099511628211ull;
        if (record->digest != digest) return 0;
    }
    return record;
}

static void hex(uint64_t value)
{
    for (int shift = 60; shift >= 0; shift -= 4)
        debug_byte("0123456789abcdef"[(value >> shift) & 15]);
}

void kmain(void)
{
    const struct air_efi_peer_prepared *prepared = LIMINE_BASE_REVISION_SUPPORTED(limine_base_revision) ? read_prepared() : 0;
    if (!prepared)
        report("srvr-iommu-kernel unsupported\n");
    else {
        report("srvr-iommu-kernel prepared root=");
        hex(prepared->root);
        report(" digest=");
        hex(prepared->digest);
        report("\n");
#ifdef SRVROS_AIR_KEEP_BOOT_IOMMU
        const struct limine_x86_64_keep_iommu_response *response = air_keep_boot_iommu.response;
        report(response && !response->revision ? "srvr-iommu-kernel keep=1\n" :
                                                 "srvr-iommu-kernel unsupported\n");
#else
        report("srvr-iommu-kernel keep=0\n");
#endif
    }
    for (;;) __asm__ volatile("cli; hlt");
}
