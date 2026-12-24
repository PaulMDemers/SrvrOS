#ifndef SRVROS_VTD_DMAR_H
#define SRVROS_VTD_DMAR_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Bounded inventory of a checksummed ACPI copy. Segment zero and
 * direct paths only. Unsupported scopes never fall back to include-all.
 * This resolves routing, not ownership, alias safety or DMA permission. */
enum vtd_scope_kind { VTD_PCI=1, VTD_IOAPIC=3, VTD_HPET=4 };
struct vtd_scope {
    uint16_t source;
    uint8_t kind, id, unit;
};
struct vtd_reservation {
    uint64_t base, end; /* Exclusive end */
    uint16_t source;
};
struct vtd_dmar {
    uint64_t registers[4];
    struct vtd_scope scopes[16];
    struct vtd_reservation reserved[8];
    uint8_t physical_bits, units, scope_count, reserved_count;
    bool interrupt_remapping, include_all;
};
bool vtd_dmar_parse(struct vtd_dmar *, const uint8_t *copy, size_t bytes);
/* Return zero for absent/unsupported sources. Non-PCI lookups require
 * both the enumeration ID and the source ID from the table. */
uint64_t vtd_dmar_unit(const struct vtd_dmar *, enum vtd_scope_kind,
                        uint16_t source, uint8_t id);
/* Check against all units and reservations, regardless of requester. */
bool vtd_dmar_unreserved(const struct vtd_dmar *, uint64_t base, uint64_t bytes);
#endif
