#include <limine.h>
#include <srvros/air_efi_peer.h>
#include <srvros/intel_dma_observe.h>

#define PAGE_BYTES 4096u
#define TABLE_BYTES (PAGE_BYTES * AIR_EFI_PEER_TABLE_PAGES)
#define RESERVATION_BYTES (TABLE_BYTES + PAGE_BYTES)

struct efi_config_entry {
    uint64_t guid_low, guid_high, address;
};

struct efi_system_table {
    uint64_t signature;
    uint8_t header_and_services[96];
    uint64_t count, config;
};

static const void *mapped(const struct limine_memmap_response *map, uint64_t direct,
                          uint64_t address, uint64_t length, uint64_t type)
{
    if (!address || address > UINT64_MAX - direct || length > UINT64_MAX - direct - address) return 0;
    for (uint64_t index = 0; index < map->entry_count; ++index) {
        const struct limine_memmap_entry *entry = map->entries[index];
        if (entry->type != type || address < entry->base) continue;
        const uint64_t offset = address - entry->base;
        if (offset <= entry->length && length <= entry->length - offset)
            return (const void *)(uintptr_t)(address + direct);
    }
    return 0;
}

static bool within_prepared(uint64_t address, uint64_t root)
{
    return address >= root && address - root < RESERVATION_BYTES;
}

const struct air_efi_peer_graphics *air_efi_peer_graphics_find(const struct air_efi_peer_prepared *record)
{
    if (!record) return 0;
    const struct air_efi_peer_graphics *sample = (const void *)(record + 1);
    for (unsigned byte = 0; byte < sizeof(sample->tag); ++byte)
        if (sample->tag[byte] != AIR_EFI_PEER_GRAPHICS_TAG[byte]) return 0;
    if (sample->command >= UINT16_MAX || sample->mmio > 1 ||
        (sample->mmio && (!(sample->command & 2) || sample->request == UINT32_MAX || sample->ack == UINT32_MAX)) ||
        (!sample->mmio && (sample->request || sample->ack))) return 0;
    return sample;
}

static const struct air_efi_peer_prepared *checked(const uint64_t *words, uint64_t root)
{
    const struct air_efi_peer_prepared *record = (const void *)(words + TABLE_BYTES / sizeof(*words));
    for (unsigned byte = 0; byte < sizeof(record->tag); ++byte)
        if (record->tag[byte] != AIR_EFI_PEER_PREPARED_TAG[byte]) return 0;
    const uint64_t irta = record->previous.irta & ~((uint64_t)PAGE_BYTES - 1);
    if (record->root != root || !record->digest || record->original_backing != 0x8c001000 ||
        !record->used || record->used > AIR_EFI_PEER_TABLE_PAGES || record->reserved != AIR_EFI_PEER_TABLE_PAGES + 1 ||
        !air_efi_peer_incumbent_valid(&record->previous) ||
        within_prepared(record->previous.root, root) || within_prepared(irta, root)) return 0;
    uint64_t digest = 14695981039346656037ull;
    const volatile uint64_t *observed = words;
    for (uint64_t word = 0; word < TABLE_BYTES / sizeof(*words); ++word)
        digest = (digest ^ observed[word]) * 1099511628211ull;
    return record->digest == digest ? record : 0;
}

const struct air_efi_peer_prepared *air_efi_peer_find(const void *system_table, uint64_t direct,
                                                      const struct limine_memmap_response *map)
{
    const uint64_t address = (uintptr_t)system_table;
    if (!map || !direct || address < direct || address % 8) return 0;
    const struct efi_system_table *table = mapped(map, direct, address - direct, sizeof(*table), LIMINE_MEMMAP_RESERVED_MAPPED);
    if (!table || table->signature != 0x5453595320494249ull || !table->count || table->count > 1024 || table->config % 8) return 0;
    const struct efi_config_entry *entries = mapped(map, direct, table->config, table->count * sizeof(*entries), LIMINE_MEMMAP_RESERVED_MAPPED);
    if (!entries) return 0;
    const struct air_efi_peer_prepared *record = 0;
    for (uint64_t index = 0; index < table->count; ++index) {
        const struct efi_config_entry *entry = &entries[index];
        if (entry->guid_low != AIR_EFI_PEER_GUID_LOW || entry->guid_high != AIR_EFI_PEER_GUID_HIGH) continue;
        if (record || entry->address < TABLE_BYTES || (entry->address % PAGE_BYTES)) return 0;
        const uint64_t root = entry->address - TABLE_BYTES;
        if (root > AIR_EFI_PEER_TABLE_LIMIT - RESERVATION_BYTES) return 0;
        const uint64_t *words = mapped(map, direct, root, RESERVATION_BYTES, LIMINE_MEMMAP_ACPI_NVS);
        if (!words || !(record = checked(words, root))) return 0;
    }
    return record;
}
