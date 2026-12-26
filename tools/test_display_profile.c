#include <srvros/display_profile.h>
#include <limine.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>

enum { ENTRY = 64, TABLE = 256 };
static uint8_t firmware[1024];

static void set_checksum(uint8_t *bytes, size_t size, size_t index) {
    bytes[index] = 0;
    for (size_t i = 0; i < size; i++) {
        if (i != index) bytes[index] -= bytes[i];
    }
}

static size_t write_table(const char *vendor, const char *model) {
    uint8_t *table = firmware + TABLE;
    memset(table, 0, sizeof(firmware) - TABLE);
    table[0] = 0; table[1] = 4; /* Preceding record with an empty string set. */
    table[6] = 1; table[7] = 6; table[10] = 1; table[11] = 2;
    size_t vendor_size = strlen(vendor) + 1, model_size = strlen(model) + 1;
    memcpy(table + 12, vendor, vendor_size);
    memcpy(table + 12 + vendor_size, model, model_size);
    return 13 + vendor_size + model_size;
}

static void entry32(size_t length) {
    uint8_t *entry = firmware + ENTRY;
    memset(entry, 0, 31);
    memcpy(entry, "_SM_", 4); entry[5] = 31; entry[6] = 2;
    memcpy(entry + 16, "_DMI_", 5);
    entry[22] = length; entry[23] = length >> 8;
    entry[24] = TABLE & 255; entry[25] = TABLE >> 8;
    set_checksum(entry + 16, 15, 5);
    set_checksum(entry, 31, 4);
}

static void entry64(size_t length) {
    uint8_t *entry = firmware + ENTRY;
    memset(entry, 0, 24);
    memcpy(entry, "_SM3_", 5); entry[6] = 24; entry[7] = 3;
    entry[12] = length; entry[13] = length >> 8;
    entry[16] = TABLE & 255; entry[17] = TABLE >> 8;
    set_checksum(entry, 24, 5);
}

int main(void) {
    struct limine_memmap_entry region = {.length = sizeof(firmware), .type = LIMINE_MEMMAP_RESERVED_MAPPED};
    struct limine_memmap_entry *entries[] = {&region};
    struct limine_memmap_response map = {.entry_count = 1, .entries = entries};
    struct limine_smbios_response smbios = {.entry_32 = firmware + ENTRY};
    uintptr_t hhdm = (uintptr_t)firmware;

    assert(display_profile_scale(2880, 1800) == 1);
    entry32(write_table("Apple Inc.", "MacBookPro11,2"));
    display_profile_init(&smbios, &map, hhdm);
    assert(display_profile_scale(2880, 1800) == 2);
    assert(display_profile_scale(2560, 1600) == 2);
    assert(display_profile_scale(1920, 1200) == 1);
    assert(display_profile_scale(2880, 1599) == 1);

    assert(!display_profile_is_pro112_board());
#ifdef SRVROS_PRO113_TRIAL
    assert(!pro113_board());
    size_t pro113=write_table("Apple Inc.", "MacBookPro11,3");
    static const char board113[]={2,6,0,0,1,2};
    static const char fields113[]="Apple Inc.\0Mac-2BD1B31983FE1663\0";
    memcpy(firmware+TABLE+pro113,board113,sizeof board113);
    memcpy(firmware+TABLE+pro113+sizeof board113,fields113,sizeof fields113);
    entry32(pro113+sizeof board113+sizeof fields113);
    display_profile_init(&smbios,&map,hhdm);
    assert(pro113_board() && !display_profile_is_pro112_board());
    smbios.entry_64=firmware+ENTRY;
    display_profile_init(&smbios,&map,hhdm);
    assert(!pro113_board());
    smbios.entry_64=NULL;
    firmware[TABLE+pro113+sizeof board113+sizeof fields113-3]^=1;
    display_profile_init(&smbios,&map,hhdm);
    assert(!pro113_board());
#endif
    size_t pro112 = write_table("Apple Inc.", "MacBookPro11,2");
    static const char board112[] = {2, 6, 0, 0, 1, 2};
    static const char fields112[] = "Apple Inc.\0Mac-3CBD00234E554E41\0";
    memcpy(firmware + TABLE + pro112, board112, sizeof board112);
    memcpy(firmware + TABLE + pro112 + sizeof board112, fields112, sizeof fields112);
    entry32(pro112 + sizeof board112 + sizeof fields112);
    display_profile_init(&smbios, &map, hhdm);
    assert(display_profile_is_pro112_board() && !display_profile_is_pro81_board());
    firmware[TABLE + pro112 + sizeof board112 + sizeof fields112 - 3] ^= 1;
    display_profile_init(&smbios, &map, hhdm);
    assert(!display_profile_is_pro112_board() && display_profile_scale(2880, 1800) == 2);

    /* The physical Pro keeps the SMBIOS entry and table in ACPI NVS. */
    region.type = LIMINE_MEMMAP_ACPI_NVS;
    display_profile_init(&smbios, &map, hhdm);
    assert(display_profile_scale(2880, 1800) == 2);
    region.type = LIMINE_MEMMAP_ACPI_RECLAIMABLE;
    display_profile_init(&smbios, &map, hhdm);
    assert(display_profile_scale(2880, 1800) == 2);
    region.type = LIMINE_MEMMAP_RESERVED;
    display_profile_init(&smbios, &map, hhdm);
    assert(display_profile_scale(2880, 1800) == 1);
    region.type = LIMINE_MEMMAP_RESERVED_MAPPED;

    entry32(write_table("Apple Inc.", "MacBookPro12,1"));
    display_profile_init(&smbios, &map, hhdm);
    assert(display_profile_scale(2560, 1600) == 2);
    assert(display_profile_scale(2559, 1600) == 1);
    assert(display_profile_scale(2560, 1599) == 1);
    assert(!display_profile_is_air61() && !display_profile_is_pro81());
    entry32(write_table("Other", "MacBookPro12,1"));
    display_profile_init(&smbios, &map, hhdm);
    assert(display_profile_scale(2560, 1600) == 1);
    entry32(write_table("Apple Inc.", "MacBookPro12,10"));
    display_profile_init(&smbios, &map, hhdm);
    assert(display_profile_scale(2560, 1600) == 1);

    entry32(write_table("Apple Inc.", "MacBookPro11,3"));
    display_profile_init(&smbios, &map, hhdm);
    assert(display_profile_scale(2880, 1800) == 1);
    assert(!display_profile_is_pro81());
    entry32(write_table("Apple Inc.", "MacBookPro8,1"));
    display_profile_init(&smbios, &map, hhdm);
    assert(display_profile_is_pro81() && display_profile_scale(1280, 800) == 1);
    assert(!display_profile_is_pro81_board());
    size_t board = write_table("Apple Inc.", "MacBookPro8,1");
    static const char record[] = {2, 6, 0, 0, 1, 2};
    static const char strings[] = "Apple Inc.\0Mac-94245B3640C91C81\0";
    memcpy(firmware + TABLE + board, record, sizeof record);
    memcpy(firmware + TABLE + board + sizeof record, strings, sizeof strings);
    entry32(board + sizeof record + sizeof strings);
    display_profile_init(&smbios, &map, hhdm);
    assert(display_profile_is_pro81_board());
    firmware[TABLE + board + sizeof record + sizeof strings - 3] ^= 1;
    display_profile_init(&smbios, &map, hhdm);
    assert(display_profile_is_pro81() && !display_profile_is_pro81_board());
    board = write_table("Apple Inc.", "MacBookAir7,1");
    memcpy(firmware + TABLE + board, record, sizeof record);
    memcpy(firmware + TABLE + board + sizeof record, "Apple Inc.\0Mac-9F18E312C5C2BF0B\0", sizeof strings);
    entry32(board + sizeof record + sizeof strings);
    display_profile_init(&smbios, &map, hhdm);
    assert(display_profile_is_air71_board() && !display_profile_is_air72_board());
    firmware[TABLE + board + sizeof record + sizeof strings - 3] ^= 1;
    display_profile_init(&smbios, &map, hhdm);
    assert(!display_profile_is_air71_board());
    entry32(write_table("Apple Inc.", "MacBookAir7,2"));
    display_profile_init(&smbios, &map, hhdm);
    assert(display_profile_scale(2880, 1800) == 1);
    assert(!display_profile_is_air61() && !display_profile_is_pro81());
    assert(!display_profile_is_air72_board());
    board = write_table("Apple Inc.", "MacBookAir7,2");
    memcpy(firmware + TABLE + board, record, sizeof record);
    memcpy(firmware + TABLE + board + sizeof record, strings, sizeof strings);
    entry32(board + sizeof record + sizeof strings);
    display_profile_init(&smbios, &map, hhdm);
    assert(!display_profile_is_air72_board());
    memcpy(firmware + TABLE + board + sizeof record, "Apple Inc.\0Mac-937CB26E2E02BB01\0", sizeof strings);
    display_profile_init(&smbios, &map, hhdm);
    assert(display_profile_is_air72_board() && !display_profile_is_pro81_board());
    /* Supply matching SMBIOS 2 and 3 tables, then contradict one at a time. */
    size_t air72_length = board + sizeof record + sizeof strings;
    entry64(air72_length);
    memcpy(firmware + 128, firmware + ENTRY, 24);
    memcpy(firmware + 512, firmware + TABLE, air72_length);
    firmware[128 + 17] = 2;
    set_checksum(firmware + 128, 24, 5);
    smbios.entry_64 = firmware + 128;
    entry32(air72_length);
    display_profile_init(&smbios, &map, hhdm);
    assert(display_profile_is_air72_board());
    firmware[512 + board - 3] = '1';
    display_profile_init(&smbios, &map, hhdm);
    assert(!display_profile_is_air72_board());
    firmware[512 + board - 3] = '2';
    firmware[TABLE + board + sizeof record + sizeof strings - 3] = 'X';
    display_profile_init(&smbios, &map, hhdm);
    assert(!display_profile_is_air72_board());
    smbios.entry_32 = NULL;
    display_profile_init(&smbios, &map, hhdm);
    assert(display_profile_is_air72_board());
    smbios.entry_32 = firmware + ENTRY;
    smbios.entry_64 = NULL;
    entry32(write_table("Apple Inc.", "MacBookAir6,1"));
    display_profile_init(&smbios, &map, hhdm);
    assert(display_profile_is_air61() && display_profile_scale(2880, 1800) == 1);
    assert(!display_profile_is_air61_board());
    board = write_table("Apple Inc.", "MacBookAir6,1");
    static const char air61_strings[] = "Apple Inc.\0Mac-35C1E88140C3E6CF\0";
    memcpy(firmware + TABLE + board, record, sizeof record);
    uint8_t *board_data = firmware + TABLE + board + sizeof record;
    memcpy(board_data, air61_strings, sizeof air61_strings);
    size_t air61_length = board + sizeof record + sizeof air61_strings;
    entry32(air61_length);
    display_profile_init(&smbios, &map, hhdm);
    assert(display_profile_is_air61_board() && !display_profile_is_pro81_board());
    assert(display_profile_is_air61_wifi_board());
    /* The other table still identifies Air7,2. Display fallback may
     * accept the first table, but neither radio may claim PCI ownership. */
    smbios.entry_64=firmware+128;
    display_profile_init(&smbios,&map,hhdm);
    assert(!display_profile_is_air61_wifi_board() && !display_profile_is_air72_board());
    smbios.entry_64=NULL;
    entry32(air61_length - 1);
    display_profile_init(&smbios, &map, hhdm);
    assert(display_profile_is_air61() && !display_profile_is_air61_board());
    entry32(air61_length);
    board_data[0] ^= 1;
    display_profile_init(&smbios, &map, hhdm);
    assert(!display_profile_is_air61_board());
    memcpy(board_data, strings, sizeof strings);
    display_profile_init(&smbios, &map, hhdm);
    assert(!display_profile_is_air61_board() && !display_profile_is_pro81_board());
    assert(!display_profile_is_air62() && !display_profile_is_air62_board());
    board = write_table("Apple Inc.", "MacBookAir6,2");
    entry32(board);
    display_profile_init(&smbios, &map, hhdm);
    assert(display_profile_is_air62() && !display_profile_is_air62_board());
    assert(!display_profile_is_air61() && display_profile_scale(1440, 900) == 1);
    static const char air_strings[] = "Apple Inc.\0Mac-7DF21CB3ED6977E5\0";
    memcpy(firmware + TABLE + board, record, sizeof record);
    memcpy(firmware + TABLE + board + sizeof record, air_strings, sizeof air_strings);
    size_t air_length = board + sizeof record + sizeof air_strings;
    entry32(air_length);
    display_profile_init(&smbios, &map, hhdm);
    assert(display_profile_is_air62_board() && !display_profile_is_pro81_board());
    assert(display_profile_is_air62_wifi_board() && !display_profile_is_air61_wifi_board());
    firmware[TABLE + air_length - 3] ^= 1;
    display_profile_init(&smbios, &map, hhdm);
    assert(display_profile_is_air62() && !display_profile_is_air62_board());
    firmware[TABLE + air_length - 3] ^= 1;
    entry64(air_length);
    smbios.entry_32 = NULL; smbios.entry_64 = firmware + ENTRY;
    display_profile_init(&smbios, &map, hhdm);
    assert(display_profile_is_air62_board() && display_profile_is_air62_wifi_board());
    /* Keep a second valid table, but advertise Air6,1 through SMBIOS 2. */
    memcpy(firmware + 128, firmware + ENTRY, 24);
    smbios.entry_64 = firmware + 128;
    smbios.entry_32 = firmware + ENTRY;
    memcpy(firmware + 512, firmware + TABLE, air_length);
    firmware[128 + 17] = 2;
    set_checksum(firmware + 128, 24, 5);
    firmware[TABLE + board - 3] = '1'; /* Last product character. */
    entry32(board);
    display_profile_init(&smbios, &map, hhdm);
    assert(!display_profile_is_air62_wifi_board());
    assert(!display_profile_is_air61_board() && !display_profile_is_air61() && !display_profile_is_air62() && !display_profile_is_air62_board());
    smbios.entry_64 = NULL;
    display_profile_init(&smbios, &map, hhdm);
    assert(display_profile_is_air61() && !display_profile_is_air62());
    entry32(write_table("Other", "MacBookAir6,2"));
    display_profile_init(&smbios, &map, hhdm);
    assert(!display_profile_is_air62() && !display_profile_is_air62_board());
    entry32(write_table("Other", "MacBookAir6,1"));
    display_profile_init(&smbios, &map, hhdm);
    assert(!display_profile_is_air61());
    entry32(write_table("Other", "MacBookPro11,2"));
    display_profile_init(&smbios, &map, hhdm);
    assert(display_profile_scale(2880, 1800) == 1);

    size_t length = write_table("Apple Inc.", "MacBookPro11,2");
    entry32(length - 1);
    display_profile_init(&smbios, &map, hhdm);
    assert(display_profile_scale(2880, 1800) == 1);
    entry32(length);
    firmware[ENTRY + 4] ^= 1;
    display_profile_init(&smbios, &map, hhdm);
    assert(display_profile_scale(2880, 1800) == 1);
    entry32(length);
    region.length = TABLE + length - 1;
    display_profile_init(&smbios, &map, hhdm);
    assert(display_profile_scale(2880, 1800) == 1);
    region.length = sizeof(firmware);

    entry64(length);
    smbios.entry_32 = NULL; smbios.entry_64 = firmware + ENTRY;
    display_profile_init(&smbios, &map, hhdm);
    assert(display_profile_scale(2880, 1800) == 2);
    board = write_table("Apple Inc.", "MacBookAir6,1");
    memcpy(firmware + TABLE + board, record, sizeof record);
    memcpy(board_data, air_strings, sizeof air_strings);
    entry64(air_length);
    display_profile_init(&smbios, &map, hhdm);
    assert(display_profile_is_air61() && !display_profile_is_air61_board() && !display_profile_is_air62_board());
    memcpy(board_data, air61_strings, sizeof air61_strings);
    entry64(air61_length);
    display_profile_init(&smbios, &map, hhdm);
    assert(display_profile_is_air61_board() && !display_profile_is_air62_board());
    display_profile_init(NULL, &map, hhdm);
    assert(!display_profile_is_air61_board());
    assert(display_profile_scale(2880, 1800) == 1);
    puts("display-profile: PASS exact Air and Pro boards, ACPI NVS and reclaimable placement, SMBIOS 2.x and 3.x, malformed and unmapped refusal");
}
