#include "machine_smbios.h"
#include <limine.h>
#include <stdbool.h>
#include <stddef.h>

enum { SMBIOS2_ENTRY_SIZE = 31, SMBIOS3_ENTRY_SIZE = 24, SMBIOS_TABLE_LIMIT = 65536 };

static bool matches(const uint8_t *data, const char *text, size_t length) {
    for (size_t i = 0; i < length; i++) {
        if (data[i] != (uint8_t)text[i]) return false;
    }
    return true;
}

static bool checksum_ok(const uint8_t *data, size_t length) {
    uint8_t sum = 0;
    for (size_t i = 0; i < length; i++) sum += data[i];
    return sum == 0;
}

static uint64_t read_le(const uint8_t *bytes, unsigned length) {
    uint64_t value = 0;
    for (unsigned i = 0; i < length; i++) value |= (uint64_t)bytes[i] << (8 * i);
    return value;
}

/* Limine maps SMBIOS pages in the HHDM. Its table mapper preserves existing
 * ACPI reclaimable/NVS entries instead of relabeling them reserved-mapped. */
static bool mapped(const struct limine_memmap_response *map, uint64_t address, uint64_t size) {
    if (!map || !map->entries) return false;
    for (uint64_t i = 0; i < map->entry_count; i++) {
        const struct limine_memmap_entry *entry = map->entries[i];
        if (!entry) return false;
        if (entry->type != LIMINE_MEMMAP_RESERVED_MAPPED && entry->type != LIMINE_MEMMAP_ACPI_NVS &&
            entry->type != LIMINE_MEMMAP_ACPI_RECLAIMABLE) continue;
        if (address < entry->base) continue;
        uint64_t offset = address - entry->base;
        if (offset < entry->length && size <= entry->length - offset) return true;
    }
    return false;
}

struct smbios_table {
    const uint8_t *data;
    size_t size;
};

static bool open_table(const void *pointer, bool entry64,
                       const struct limine_memmap_response *map, uint64_t hhdm,
                       struct smbios_table *out) {
    uint64_t virtual = (uintptr_t)pointer;
    size_t length = entry64 ? SMBIOS3_ENTRY_SIZE : SMBIOS2_ENTRY_SIZE;
    if (!hhdm || !virtual || virtual < hhdm || length - 1 > UINT64_MAX - virtual ||
        !mapped(map, virtual - hhdm, length)) return false;
    const uint8_t *entry = pointer;
    uint64_t size, address;
    if (entry64) {
        if (!matches(entry, "_SM3_", 5) || entry[6] != length || !checksum_ok(entry, length)) return false;
        size = read_le(entry + 12, 4);
        address = read_le(entry + 16, 8);
    } else {
        if (!matches(entry, "_SM_", 4) || entry[5] != length || !checksum_ok(entry, length) ||
            !matches(entry + 16, "_DMI_", 5) || !checksum_ok(entry + 16, length - 16)) return false;
        size = read_le(entry + 22, 2);
        address = read_le(entry + 24, 4);
    }
    if (!address || !size || size > SMBIOS_TABLE_LIMIT || address > UINT64_MAX - hhdm ||
        size - 1 > UINT64_MAX - (hhdm + address) || !mapped(map, address, size)) return false;
    out->data = (const uint8_t *)(uintptr_t)(hhdm + address);
    out->size = size;
    return true;
}

/* end points at the first byte of a verified double NUL. Returned strings
 * never outlive this scan and never appear in a report. */
static const char *field(const uint8_t *record, size_t end, unsigned wanted) {
    size_t start = record[1];
    for (unsigned index = 1; start < end; index++) {
        if (index == wanted) return (const char *)(record + start);
        while (start < end && record[start]) start++;
        start++;
    }
    return NULL;
}

static struct machine_detection read_entry(const void *pointer, bool entry64,
    const struct limine_memmap_response *map, uint64_t hhdm, struct machine_hints *hints) {
    struct smbios_table table;
    if (hints) *hints = (struct machine_hints){0};
    if (!pointer) return (struct machine_detection){MACHINE_MISSING, NULL};
    if (!open_table(pointer, entry64, map, hhdm, &table))
        return (struct machine_detection){MACHINE_MALFORMED, NULL};

    const uint8_t *entry = pointer;
    const char *vendor[2] = {NULL, NULL}, *product[2] = {NULL, NULL};
    bool seen[2] = {false, false}, duplicate = false, finished = false;
    bool malformed = entry64 ? entry[7] != 3 : entry[6] != 2;
    unsigned count = 0;
    while (table.size >= 6) {
        const uint8_t *record = table.data;
        unsigned type = record[0], length = record[1];
        if (length < 4 || length > table.size - 2) break;
        size_t end = length;
        while (end < table.size - 1 && (record[end] || record[end + 1])) end++;
        if (end == table.size - 1) break;
        count++;
        table.data += end + 2;
        table.size -= end + 2;
        if (type == 127) {
            /* SMBIOS 3 gives a maximum size. SMBIOS 2 gives an exact
             * byte length and structure count including the end marker. */
            finished = length == 4 && end == 4 &&
                (entry64 || (!table.size && count == read_le(entry + 28, 2)));
            break;
        }
        if (type != 1 && type != 2) continue;
        unsigned i = type - 1;
        if (seen[i]) {
            duplicate = true;
            continue;
        }
        seen[i] = true;
        if (length >= 6) {
            vendor[i] = field(record, end, record[4]);
            product[i] = field(record, end, record[5]);
        }
        if (length < 8 || !vendor[i] || !product[i]) malformed = true;
    }

    struct machine_detection result = machine_match(vendor[0], product[0], vendor[1], product[1]);
    if (hints) {
        hints->model = machine_model_hint(vendor[0], product[0]);
        if (result.profile) hints->pair = result.profile->id;
    }
    if (!finished || malformed) return (struct machine_detection){MACHINE_MALFORMED, NULL};
    if (duplicate) return (struct machine_detection){MACHINE_CONFLICT, NULL};
    return result;
}

struct machine_detection machine_identify(const struct limine_smbios_response *smbios,
    const struct limine_memmap_response *map, uint64_t hhdm, struct machine_hints hints[2]) {
    const void *entry32 = smbios ? smbios->entry_32 : NULL;
    const void *entry64 = smbios ? smbios->entry_64 : NULL;
    struct machine_detection a = read_entry(entry32, false, map, hhdm, hints);
    struct machine_detection b = read_entry(entry64, true, map, hhdm, hints ? &hints[1] : NULL);
    if (!entry32) return b;
    if (!entry64) return a;
    if (a.status == MACHINE_MALFORMED || b.status == MACHINE_MALFORMED)
        return (struct machine_detection){MACHINE_MALFORMED, NULL};
    if (a.status != b.status || a.profile != b.profile)
        return (struct machine_detection){MACHINE_CONFLICT, NULL};
    return a;
}

struct machine_detection machine_detect(const struct limine_smbios_response *smbios,
                                        const struct limine_memmap_response *map, uint64_t hhdm) {
    return machine_identify(smbios, map, hhdm, NULL);
}
