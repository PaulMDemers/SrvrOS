#include <srvros/machine_profile.h>
#include <srvros/display_profile.h>
#include "../kernel/src/machine_boot.h"
#include <limine.h>
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* Expectations from the unit records, independent of the kernel's registry. */
static const struct expected {
    enum machine_id id;
    const char *model, *board;
    unsigned input, scale, topcase;
} units[] = {
    {MACHINE_AIR61, "MacBookAir6,1", "Mac-35C1E88140C3E6CF", MACHINE_XHCI, 1, 0x0290},
    {MACHINE_AIR62, "MacBookAir6,2", "Mac-7DF21CB3ED6977E5", MACHINE_XHCI, 1, 0x0291},
    {MACHINE_AIR71, "MacBookAir7,1", "Mac-9F18E312C5C2BF0B", MACHINE_XHCI, 1, 0x0290},
    {MACHINE_AIR72, "MacBookAir7,2", "Mac-937CB26E2E02BB01", MACHINE_XHCI, 1, 0x0291},
    {MACHINE_PRO81, "MacBookPro8,1", "Mac-94245B3640C91C81", MACHINE_EHCI, 1, 0x0245},
    {MACHINE_PRO112, "MacBookPro11,2", "Mac-3CBD00234E554E41", MACHINE_XHCI, 2, 0x0262},
    {MACHINE_PRO121, "MacBookPro12,1", "Mac-E43C1C25D4880AD6", MACHINE_XHCI, 2, 0x0273},
};

enum { ENTRY2 = 64, ENTRY3 = 128, TABLE2 = 256, TABLE3 = 768, CAPACITY = 512 };
static uint8_t firmware[TABLE3 + CAPACITY];
static struct limine_memmap_entry region = {
    .length = sizeof firmware, .type = LIMINE_MEMMAP_RESERVED_MAPPED
};
static struct limine_memmap_entry *regions[] = {&region};
static struct limine_memmap_response map = {.entry_count = 1, .entries = regions};
static struct limine_smbios_response both = {
    .entry_32 = firmware + ENTRY2, .entry_64 = firmware + ENTRY3
};

static void put_le(uint8_t *p, uint64_t value, unsigned bytes) {
    for (unsigned i = 0; i < bytes; i++) p[i] = (uint8_t)(value >> (8 * i));
}

static void checksum(uint8_t *data, size_t size, size_t field) {
    data[field] = 0;
    for (size_t i = 0; i < size; i++) if (i != field) data[field] -= data[i];
}

static void entry(bool v3, size_t size, unsigned count) {
    if (v3) {
        uint8_t *p = firmware + ENTRY3;
        memset(p, 0, 24);
        memcpy(p, "_SM3_", 5);
        p[6] = 24; p[7] = 3; p[10] = 1;
        put_le(p + 12, size, 4);
        put_le(p + 16, TABLE3, 8);
        checksum(p, 24, 5);
    } else {
        uint8_t *p = firmware + ENTRY2;
        memset(p, 0, 31);
        memcpy(p, "_SM_", 4);
        p[5] = 31; p[6] = 2; p[7] = 8;
        memcpy(p + 16, "_DMI_", 5);
        put_le(p + 22, size, 2);
        put_le(p + 24, TABLE2, 4);
        put_le(p + 28, count, 2);
        checksum(p + 16, 15, 5);
        checksum(p, 31, 4);
    }
}

/* Use non-default string indices so a comparison at a fixed offset cannot pass. */
static uint8_t *record(uint8_t *p, unsigned type, unsigned handle, const char *name) {
    p[0] = type;
    p[1] = type == 1 ? 27 : 15;
    put_le(p + 2, handle, 2);
    p[4] = 2; p[5] = 3;
    p += p[1];
    static const char fields[] = "Other\0Apple Inc.";
    memcpy(p, fields, sizeof fields);
    p += sizeof fields;
    memcpy(p, name, strlen(name) + 1);
    p += strlen(name) + 1;
    *p++ = 0;
    return p;
}

struct table { uint8_t *model, *board, *end; size_t size; };

static struct table table(bool v3, const char *model, const char *board, unsigned duplicate) {
    uint8_t *base = firmware + (v3 ? TABLE3 : TABLE2);
    memset(base, 0, CAPACITY);
    base[1] = 18; /* Unrelated Type 0, with an empty string set. */
    uint8_t *p = base + 20;
    struct table t = {.model = p};
    unsigned count = 1;
    if (model) p = record(p, 1, count++, model);
    t.board = p;
    if (board) p = record(p, 2, count++, board);
    if (duplicate) p = record(p, duplicate, count++, duplicate == 1 ? model : board);
    t.end = p;
    p[0] = 127; p[1] = 4;
    put_le(p + 2, 0xffff, 2);
    t.size = (size_t)(p + 6 - base);
    assert(t.size <= CAPACITY);
    entry(v3, t.size, count + 1);
    return t;
}

static struct machine_detection detect(bool v2, bool v3) {
    struct limine_smbios_response entries = both;
    if (!v2) entries.entry_32 = NULL;
    if (!v3) entries.entry_64 = NULL;
    return machine_detect(&entries, &map, (uintptr_t)firmware);
}

static void matched(struct machine_detection d, const struct expected *unit) {
    assert(d.status == MACHINE_MATCHED && d.profile);
    assert(d.profile->id == unit->id);
    assert(!strcmp(d.profile->model, unit->model) && !strcmp(d.profile->board, unit->board));
    assert((unsigned)d.profile->input == unit->input && d.profile->scale == unit->scale);
    assert(d.profile->topcase == unit->topcase);
}

static void refused(struct machine_detection d) {
    assert(d.status != MACHINE_MATCHED && !d.profile);
}

static void expect(struct machine_detection d, enum machine_status status) {
    refused(d);
    assert(d.status == status);
}

static void matrix(void) {
    const size_t n = sizeof units / sizeof units[0];
    assert(n + 1 == MACHINE_COUNT);
    for (size_t i = 0; i < n; i++) {
        const struct expected *u = &units[i];
        table(false, u->model, u->board, 0);
        matched(detect(true, false), u);
        for (size_t j = 0; j < n; j++) {
            table(true, units[j].model, units[j].board, 0);
            matched(detect(false, true), &units[j]);
            if (i == j) matched(detect(true, true), u);
            else {
                expect(detect(true, true), MACHINE_CONFLICT);
                table(true, u->model, units[j].board, 0);
                expect(detect(false, true), MACHINE_UNSUPPORTED);
                refused(detect(true, true));
            }
        }
    }
}

static void identities(void) {
    const struct expected *u = &units[0];
    table(false, u->model, NULL, 0);
    expect(detect(true, false), MACHINE_MISSING);
    table(true, NULL, u->board, 0);
    refused(detect(true, true)); /* Never join records from separate tables. */
    table(true, "MacBookPro11,3", units[5].board, 0);
    expect(detect(false, true), MACHINE_UNSUPPORTED);
    table(true, "Macmini7,1", units[2].board, 0);
    expect(detect(false, true), MACHINE_UNSUPPORTED);
    table(true, "MacBookPro12,10", units[6].board, 0);
    expect(detect(false, true), MACHINE_UNSUPPORTED);
    for (unsigned type = 1; type <= 2; type++) {
        table(false, u->model, u->board, type);
        expect(detect(true, false), MACHINE_CONFLICT);
        struct table t = table(true, u->model, u->board, 0);
        uint8_t *p = type == 1 ? t.model : t.board;
        p[4] = 1; /* Manufacturer is Other. */
        expect(detect(false, true), MACHINE_UNSUPPORTED);
        p[4] = 2; p[5] = 4;
        refused(detect(false, true));
        p[5] = 0;
        refused(detect(false, true));
        p[5] = 3; p[1] = 3;
        expect(detect(false, true), MACHINE_MALFORMED);
    }
    struct table t = table(true, u->model, u->board, 0);
    /* The 3.x field is a maximum. Garbage after Type 127 is outside the table. */
    memset(t.end + 6, 0xff, CAPACITY - t.size);
    entry(true, CAPACITY, 0);
    matched(detect(false, true), u);
    entry(true, (size_t)(t.end - (firmware + TABLE3)) - 1, 0);
    expect(detect(false, true), MACHINE_MALFORMED); /* Unterminated Type 2. */
    entry(true, t.size - 6, 0);
    expect(detect(false, true), MACHINE_MALFORMED); /* No end marker. */
    entry(true, t.size, 0);
    t.end[1] = 5;
    expect(detect(false, true), MACHINE_MALFORMED);
    t = table(false, u->model, u->board, 0);
    entry(false, t.size, 3);
    expect(detect(true, false), MACHINE_MALFORMED);
    entry(false, t.size + 1, 4);
    expect(detect(true, false), MACHINE_MALFORMED);
}

static void boot_cache(void) {
    const struct expected *pro = &units[6];
    const uintptr_t base = (uintptr_t)firmware;
    table(false, pro->model, pro->board, 0);
    table(true, pro->model, pro->board, 0);
    display_profile_init(&both, &map, base);
    matched(machine_current(), pro);
    firmware[ENTRY3 + 5] ^= 1;
    matched(machine_current(), pro); /* No firmware re-read after boot. */
    display_profile_init(&both, &map, base);
    expect(machine_current(), MACHINE_MALFORMED);
    assert(display_profile_scale(2560, 1600) == 2);
    display_profile_init(NULL, &map, base);
    expect(machine_current(), MACHINE_MISSING);
    assert(display_profile_scale(2560, 1600) == 1);
    table(true, pro->model, pro->board, 0);
    display_profile_init(&both, &map, base);
    matched(machine_current(), pro);
}

static void boot_modes(void) {
    struct limine_file marker = {.string = "srvros-machine-probe-v1"};
    struct limine_file archive = {.string = "initramfs"};
    struct limine_file *files[] = {&archive, &marker};
    struct limine_module_response modules = {.module_count = 1, .modules = files};
    const char *probe = "srvros.machine=observe";
    assert(machine_boot_mode("", NULL) == MACHINE_LEGACY);
    assert(machine_boot_mode("srvros.storage=ram", &modules) == MACHINE_LEGACY);
    assert(machine_boot_mode("srvros.machine-other=1", &modules) == MACHINE_LEGACY);
    assert(machine_boot_mode(probe, NULL) == MACHINE_REFUSE);
    assert(machine_boot_mode(probe, &modules) == MACHINE_REFUSE);
    modules.module_count = 2;
    assert(machine_boot_mode(probe, &modules) == MACHINE_REFUSE);
    modules.module_count = 1;
    modules.modules++;
    assert(machine_boot_mode(probe, &modules) == MACHINE_OBSERVE);
    assert(machine_boot_mode("", &modules) == MACHINE_REFUSE);
    const char *bad[] = {"srvros.machine", "srvros.machine=air72", "srvros.machine=observe ",
        "srvros.machine=observe srvros.machine=observe", "srvros.storage=ram\tsrvros.machine=observe",
        "srvros.machine=observe srvros.storage=ram"};
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        assert(machine_boot_mode(bad[i], &modules) == MACHINE_REFUSE);
        assert(machine_boot_mode(bad[i], NULL) == MACHINE_REFUSE);
    }
}

static void firmware_faults(void) {
    const struct expected *u = &units[3];
    table(false, u->model, u->board, 0);
    struct table t = table(true, u->model, u->board, 0);
    matched(detect(true, true), u);
    firmware[ENTRY3 + 5] ^= 1;
    expect(detect(true, true), MACHINE_MALFORMED);
    firmware[ENTRY3 + 5] ^= 1;
    firmware[ENTRY2 + 21] ^= 1;
    checksum(firmware + ENTRY2, 31, 4); /* Only the intermediate checksum is bad. */
    expect(detect(true, true), MACHINE_MALFORMED);
    entry(false, t.size, 4);
    firmware[ENTRY2 + 6] = 1;
    checksum(firmware + ENTRY2, 31, 4);
    expect(detect(true, true), MACHINE_MALFORMED);
    entry(false, t.size, 4);
    firmware[ENTRY3 + 7] = 2;
    checksum(firmware + ENTRY3, 24, 5);
    expect(detect(true, true), MACHINE_MALFORMED);
    entry(true, t.size, 0);
    region.type = LIMINE_MEMMAP_ACPI_NVS;
    matched(detect(true, true), u);
    region.type = LIMINE_MEMMAP_ACPI_RECLAIMABLE;
    matched(detect(true, true), u);
    region.type = LIMINE_MEMMAP_RESERVED;
    refused(detect(true, true));
    region.type = LIMINE_MEMMAP_RESERVED_MAPPED;
    region.length = TABLE3 + t.size - 1;
    refused(detect(true, true));
    region.length = ENTRY2 + 30;
    refused(detect(true, false));
    region.length = sizeof firmware;
    entry(true, 0, 0);
    refused(detect(true, true));
    entry(true, 65537, 0);
    refused(detect(false, true));
    put_le(firmware + ENTRY3 + 16, UINT64_MAX - 1, 8);
    put_le(firmware + ENTRY3 + 12, t.size, 4);
    checksum(firmware + ENTRY3, 24, 5);
    refused(detect(false, true));
    entry(true, t.size, 0);
    matched(detect(true, true), u);
    expect(detect(false, false), MACHINE_MISSING);
    refused(machine_detect(NULL, &map, (uintptr_t)firmware));
    refused(machine_detect(&both, NULL, (uintptr_t)firmware));
    refused(machine_detect(&both, &map, 0));
}

int main(void) {
    matrix();
    identities();
    firmware_faults();
    boot_cache();
    boot_modes();
    puts("machine-profile: PASS seven exact pairs, SMBIOS 2/3 agreement and invalid firmware refusal");
}
