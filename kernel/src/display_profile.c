#include <srvros/display_profile.h>
#include <limine.h>
#include <stdbool.h>
#include <stddef.h>

enum { SMBIOS2_ENTRY_SIZE = 31, SMBIOS3_ENTRY_SIZE = 24, SMBIOS_TABLE_LIMIT = 65536 };

static bool retina_pro, pro112_board;
static bool air61, air61_board, air61_wifi_board, air62, air62_board, air62_wifi_board, air71_board, air72_board;
static bool pro81, pro81_board;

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
    for (uint64_t i = 0; i < map->entry_count; i++) {
        const struct limine_memmap_entry *entry = map->entries[i];
        if (entry->type != LIMINE_MEMMAP_RESERVED_MAPPED && entry->type != LIMINE_MEMMAP_ACPI_NVS &&
            entry->type != LIMINE_MEMMAP_ACPI_RECLAIMABLE) continue;
        if (address < entry->base) continue;
        uint64_t offset = address - entry->base;
        if (offset < entry->length && size <= entry->length - offset) return true;
    }
    return false;
}

static bool apple_product(const uint8_t *table, size_t size, unsigned record,
                                  const char *model, size_t model_size) {
    while (size >= 4) {
        unsigned type = table[0], formatted = table[1];
        if (type == 127 || formatted < 4 || formatted > size - 2) return false;
        size_t end = formatted;
        while (end < size - 1 && (table[end] || table[end + 1])) end++;
        if (end == size - 1) return false;
        if (type == record) {
            if (formatted < 6 || !table[4] || !table[5]) return false;
            bool apple = false, product = false;
            size_t start = formatted;
            for (unsigned index = 1; start < end; index++) {
                size_t stop = start;
                while (stop < end && table[stop]) stop++;
                size_t length = stop - start;
                if (index == table[4]) apple = length == sizeof("Apple Inc.") - 1 &&
                    matches(table + start, "Apple Inc.", length);
                if (index == table[5]) product = length == model_size &&
                    matches(table + start, model, length);
                start = stop + 1;
            }
            return apple && product;
        }
        table += end + 2;
        size -= end + 2;
    }
    return false;
}

static bool probe_entry(const void *pointer, bool entry64,
                        const struct limine_memmap_response *map, uint64_t hhdm,
                        const char *model, size_t model_size, const char *board, size_t board_size) {
    uint64_t virtual = (uintptr_t)pointer;
    size_t length = entry64 ? SMBIOS3_ENTRY_SIZE : SMBIOS2_ENTRY_SIZE;
    if (!virtual || virtual < hhdm || length - 1 > UINT64_MAX - virtual ||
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
    return address && size && size <= SMBIOS_TABLE_LIMIT && address <= UINT64_MAX - hhdm &&
        size - 1 <= UINT64_MAX - (hhdm + address) && mapped(map, address, size) &&
        apple_product((const uint8_t *)(uintptr_t)(hhdm + address), size, 1, model, model_size) &&
        (!board || apple_product((const uint8_t *)(uintptr_t)(hhdm + address), size, 2,
            board, board_size));
}

static bool probe_model(const struct limine_smbios_response *smbios,
                        const struct limine_memmap_response *map, uint64_t hhdm,
                        const char *model, size_t size, const char *board, size_t board_size) {
    return smbios && map && hhdm && (probe_entry(smbios->entry_32, false, map, hhdm, model, size, board, board_size) ||
        probe_entry(smbios->entry_64, true, map, hhdm, model, size, board, board_size));
}

/* For PCI ownership every advertised entry must independently match. */
static bool radio_board(const struct limine_smbios_response *smbios,
                        const struct limine_memmap_response *map,uint64_t hhdm,
                        const char *model,size_t size,const char *board,size_t board_size) {
    return smbios && map && hhdm && (smbios->entry_32 || smbios->entry_64) &&
        (!smbios->entry_32 || probe_entry(smbios->entry_32,false,map,hhdm,model,size,board,board_size)) &&
        (!smbios->entry_64 || probe_entry(smbios->entry_64,true,map,hhdm,model,size,board,board_size));
}

#ifdef SRVROS_PRO113_TRIAL
static bool board113;
bool pro113_board(void) { return board113; }
#endif
void display_profile_init(const struct limine_smbios_response *smbios,
                          const struct limine_memmap_response *memmap, uint64_t hhdm) {
#ifdef SRVROS_PRO113_TRIAL
    static const char model113[]="MacBookPro11,3", id113[]="Mac-2BD1B31983FE1663";
    board113=radio_board(smbios,memmap,hhdm,model113,sizeof model113-1,id113,sizeof id113-1);
#endif
    static const char pro_board[] = "Mac-94245B3640C91C81";
    static const char air72_id[] = "Mac-937CB26E2E02BB01";
    static const char air_board[] = "Mac-7DF21CB3ED6977E5";
    retina_pro = probe_model(smbios, memmap, hhdm, "MacBookPro11,2", sizeof("MacBookPro11,2") - 1, NULL, 0) ||
        probe_model(smbios, memmap, hhdm, "MacBookPro12,1", sizeof("MacBookPro12,1") - 1, NULL, 0);
    /* The private radio profile can grant PCI bus mastering. Require
     * every supplied entry to identify the same exact model and board. */
    static const char air71_id[] = "Mac-9F18E312C5C2BF0B";
    air71_board = radio_board(smbios,memmap,hhdm,"MacBookAir7,1",sizeof("MacBookAir7,1")-1,
                              air71_id,sizeof air71_id-1);
    static const char air72_model[] = "MacBookAir7,2";
    air72_board = radio_board(smbios,memmap,hhdm,air72_model,sizeof air72_model-1,air72_id,sizeof air72_id-1);
    static const char pro112_id[] = "Mac-3CBD00234E554E41";
    pro112_board = retina_pro && probe_model(smbios, memmap, hhdm, "MacBookPro11,2",
        sizeof("MacBookPro11,2") - 1, pro112_id, sizeof(pro112_id) - 1);
    air61 = probe_model(smbios, memmap, hhdm, "MacBookAir6,1", sizeof("MacBookAir6,1") - 1, NULL, 0);
    air62 = probe_model(smbios, memmap, hhdm, "MacBookAir6,2", sizeof("MacBookAir6,2") - 1, NULL, 0);
    /* Conflicting SMBIOS 2/3 entries cannot grant either Air profile. */
    if (air61 && air62) air61 = air62 = false;
    static const char air61_id[] = "Mac-35C1E88140C3E6CF";
    air61_board = air61 && probe_model(smbios, memmap, hhdm, "MacBookAir6,1", sizeof("MacBookAir6,1") - 1,
                                        air61_id, sizeof(air61_id) - 1);
    air61_wifi_board = air61_board && radio_board(smbios,memmap,hhdm,"MacBookAir6,1",
        sizeof("MacBookAir6,1")-1,air61_id,sizeof air61_id-1);
    air62_board = air62 && probe_model(smbios, memmap, hhdm, "MacBookAir6,2", sizeof("MacBookAir6,2") - 1,
                                        air_board, sizeof(air_board) - 1);
    air62_wifi_board = air62_board && radio_board(smbios,memmap,hhdm,"MacBookAir6,2",
        sizeof("MacBookAir6,2")-1,air_board,sizeof air_board-1);
    pro81 = probe_model(smbios, memmap, hhdm, "MacBookPro8,1", sizeof("MacBookPro8,1") - 1, NULL, 0);
    pro81_board = pro81 && probe_model(smbios, memmap, hhdm, "MacBookPro8,1", sizeof("MacBookPro8,1") - 1,
                                        pro_board, sizeof(pro_board) - 1);
}

bool display_profile_is_air71_board(void) { return air71_board; }
bool display_profile_is_air72_board(void) { return air72_board; }
bool display_profile_is_pro112_board(void) { return pro112_board; }
bool display_profile_is_air61_wifi_board(void) { return air61_wifi_board; }
bool display_profile_is_air61_board(void) { return air61_board; }
bool display_profile_is_air62(void) { return air62; }
bool display_profile_is_air62_wifi_board(void) { return air62_wifi_board; }
bool display_profile_is_air62_board(void) { return air62_board; }
bool display_profile_is_air61(void) { return air61; }
bool display_profile_is_pro81_board(void) { return pro81_board; }
bool display_profile_is_pro81(void) { return pro81; }

unsigned display_profile_scale(uint64_t width, uint64_t height) {
    return retina_pro && width >= 2560 && height >= 1600 ? 2 : 1;
}
