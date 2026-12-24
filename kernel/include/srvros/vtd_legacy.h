#ifndef SRVROS_VTD_LEGACY_H
#define SRVROS_VTD_LEGACY_H
#include <srvros/dma.h>
#include <stddef.h>

/* Segment zero legacy translation, four-level walk with 4 KiB leaves.
 * One domain per source, no pass-through, no shared physical pages.
 * A zero vector leaves the interrupt entry absent. Nonzero vectors use
 * fixed edge delivery to APIC 0 with complete requester-ID validation.
 * The caller reserves vectors and verifies capabilities and source aliases. */
struct vtd_requester {
    uint16_t source, domain;
    uint8_t vector, interrupt_index;
};
struct vtd_range {
    uint16_t source;
    struct dma_mapping mapping;
};
struct vtd_layout {
    uint64_t *arena;
    uint64_t physical;
    size_t pages;
    unsigned physical_bits;
    const struct vtd_requester *devices;
    size_t device_count;
    const struct vtd_range *ranges;
    size_t range_count;
};

/* Only unpublished, exclusively owned RAM. First four pages are root,
 * IR table, invalidation queue and status. Returns the number of pages
 * used, or zero on failure. Never publish a failed construction.
 * The caller proves RAM type, reservations, table visibility and lifetime,
 * and validates the unit's domain count and supported address widths. */
size_t vtd_legacy_build(const struct vtd_layout *);
/* Rebuild in separate unpublished scratch space with the same physical
 * base. The result describes the expected device view after revocation.
 * The queue and status pages are always blank. */
size_t vtd_legacy_revoked(const struct vtd_layout *, uint16_t source);

/* Four 128-bit descriptors for a legacy invalidation queue. NULL target
 * selects global invalidation. A specific target requires an MSI entry.
 * The caller reserves a fresh aligned wait line and token for each batch. */
struct vtd_batch { uint64_t words[8]; };
bool vtd_legacy_batch(struct vtd_batch *, const struct vtd_requester *target,
                      uint64_t status, uint32_t token);
#endif
