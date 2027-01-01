#include "machine_smbios.h"
#include <stdbool.h>
#include <stddef.h>

/* One row per captured pair. See docs/unified-machine-image.md and the unit
 * records. Neither the GPU nor the DSDT distinguishes the sibling Airs. */
static const struct machine_profile catalog[] = {
    {MACHINE_AIR61,  "MacBookAir6,1",  "Mac-35C1E88140C3E6CF", MACHINE_XHCI, 1, 0x0290},
    {MACHINE_AIR62,  "MacBookAir6,2",  "Mac-7DF21CB3ED6977E5", MACHINE_XHCI, 1, 0x0291},
    {MACHINE_AIR71,  "MacBookAir7,1",  "Mac-9F18E312C5C2BF0B", MACHINE_XHCI, 1, 0x0290},
    {MACHINE_AIR72,  "MacBookAir7,2",  "Mac-937CB26E2E02BB01", MACHINE_XHCI, 1, 0x0291},
    {MACHINE_PRO81,  "MacBookPro8,1",  "Mac-94245B3640C91C81", MACHINE_EHCI, 1, 0x0245},
    {MACHINE_PRO112, "MacBookPro11,2", "Mac-3CBD00234E554E41", MACHINE_XHCI, 2, 0x0262},
    {MACHINE_PRO121, "MacBookPro12,1", "Mac-E43C1C25D4880AD6", MACHINE_XHCI, 2, 0x0273},
};
_Static_assert(sizeof catalog / sizeof catalog[0] == MACHINE_COUNT - 1, "incomplete machine catalog");

static bool equal(const char *a, const char *b) {
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}

const char *machine_status_name(enum machine_status status) {
    switch (status) {
    case MACHINE_MISSING: return "missing";
    case MACHINE_MALFORMED: return "malformed";
    case MACHINE_CONFLICT: return "conflict";
    case MACHINE_UNSUPPORTED: return "unsupported";
    case MACHINE_MATCHED: return "matched";
    }
    return "invalid";
}

const char *machine_input_name(enum machine_input input) {
    switch (input) {
    case MACHINE_XHCI: return "xhci";
    case MACHINE_EHCI: return "ehci";
    }
    return "none";
}

struct machine_detection machine_match(const char *vendor, const char *model,
                                       const char *board_vendor, const char *board) {
    if (!vendor || !*vendor || !model || !*model || !board_vendor || !*board_vendor || !board || !*board)
        return (struct machine_detection){MACHINE_MISSING, NULL};
    const struct machine_profile *match = NULL;
    if (equal(vendor, "Apple Inc.") && equal(board_vendor, "Apple Inc.")) {
        for (size_t i = 0; i < sizeof catalog / sizeof catalog[0]; i++) {
            if (!equal(model, catalog[i].model) || !equal(board, catalog[i].board)) continue;
            if (match) return (struct machine_detection){MACHINE_CONFLICT, NULL};
            match = &catalog[i];
        }
    }
    return (struct machine_detection){match ? MACHINE_MATCHED : MACHINE_UNSUPPORTED, match};
}

enum machine_id machine_model_hint(const char *vendor, const char *model) {
    if (vendor && model && equal(vendor, "Apple Inc.")) {
        for (size_t i = 0; i < sizeof catalog / sizeof catalog[0]; i++)
            if (equal(model, catalog[i].model)) return catalog[i].id;
    }
    return MACHINE_UNKNOWN;
}
