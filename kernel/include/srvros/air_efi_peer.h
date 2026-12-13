#ifndef SRVROS_AIR_EFI_PEER_H
#define SRVROS_AIR_EFI_PEER_H

#include <stdint.h>
#include <srvros/intel_dma_observe.h>

#define AIR_EFI_PEER_GUID_LOW 0x4f3b82df4047fba3ull
#define AIR_EFI_PEER_GUID_HIGH 0x1186613c5635f19cull
#define AIR_EFI_PEER_PREPARED_TAG "AIRPRP02"
#define AIR_EFI_PEER_GRAPHICS_TAG "AIRGFX01"
#define AIR_EFI_PEER_LIFETIME_TAG "AIRLIF01"
#define AIR_EFI_PEER_LIFETIME_OFFSET 256u
#define AIR_EFI_PEER_CLONE_TAG "AIRCLN01"
#define AIR_EFI_PEER_CLONE_OFFSET 384u
#define AIR_EFI_PEER_CLONE_PAGES 128u
#define AIR_EFI_PEER_TABLE_PAGES 16u
#define AIR_EFI_PEER_TABLE_LIMIT 0x10000000u
#define AIR_EFI_PEER_DISABLED_GSTS 0x41000000u
#define AIR_EFI_PEER_FIRMWARE_GSTS 0xc3000000u

struct air_efi_peer_incumbent {
    uint32_t unit, status;
    uint64_t root, irta;
};

static inline bool air_efi_peer_incumbent_valid(const struct air_efi_peer_incumbent *prior)
{
    const uint64_t irta_page = prior->irta & ~UINT64_C(4095);
    return prior->unit == INTEL_DMA_AIR_PEER_UNIT && intel_dma_ordinary_low_page(prior->root) &&
           (!irta_page || (intel_dma_ordinary_low_page(irta_page) && irta_page != prior->root)) &&
           (prior->status == AIR_EFI_PEER_DISABLED_GSTS ||
            (prior->status == AIR_EFI_PEER_FIRMWARE_GSTS && irta_page && (prior->irta & 4095u) == 7));
}

static inline bool air_efi_peer_matches_disabled(const struct air_efi_peer_incumbent *prior,
                                                 uint32_t status, uint64_t root, uint64_t irta)
{
    return air_efi_peer_incumbent_valid(prior) && status == AIR_EFI_PEER_DISABLED_GSTS &&
           prior->root == root && prior->irta == irta;
}

/* Prepared EFI NVS, with no live DMA owner or completion authority. */
struct air_efi_peer_prepared {
    uint8_t tag[8];
    uint64_t root, digest, original_backing;
    uint32_t used, reserved;
    struct air_efi_peer_incumbent previous;
};

_Static_assert(sizeof(struct air_efi_peer_prepared) == 64, "Air EFI peer record layout");

/* Optional observation immediately after the prepared record in the same NVS page. */
struct air_efi_peer_graphics {
    uint8_t tag[8];
    uint32_t command, request, ack, mmio;
};

_Static_assert(sizeof(struct air_efi_peer_graphics) == 24, "Air EFI graphics observation layout");
_Static_assert(sizeof(struct air_efi_peer_prepared) + sizeof(struct air_efi_peer_graphics) <= 128,
               "Air EFI observation must precede loader scratch");

/* Call only with a record returned by air_efi_peer_find. */
const struct air_efi_peer_graphics *air_efi_peer_graphics_find(const struct air_efi_peer_prepared *);

/* Optional read-only feasibility evidence. Writable bits correspond to the
 * two empty candidate arenas and then the incumbent interrupt table. */
struct air_efi_peer_lifetime {
    uint8_t tag[8];
    uint64_t arena[2], irta_begin, irta_end, irta_attributes, audit_digest;
    uint32_t irta_type, writable, audit_pages, padding;
};

_Static_assert(sizeof(struct air_efi_peer_lifetime) == 72, "Air EFI peer lifetime layout");

struct limine_memmap_response;
struct air_efi_peer_lifetime_report {
    struct air_efi_peer_lifetime efi;
    uint64_t irta_type;
    uint32_t arenas_reserved;
};

bool air_efi_peer_lifetime_find(const struct air_efi_peer_prepared *, const struct limine_memmap_response *,
                                struct air_efi_peer_lifetime_report *);

/* An unpublished copy. The loader never uses this receipt to program VT-d. */
struct air_efi_peer_clone {
    uint8_t tag[8];
    uint64_t root, digest, source_digest;
    uint32_t pages, padding;
};

_Static_assert(sizeof(struct air_efi_peer_clone) == 40, "Air EFI peer clone layout");
_Static_assert(AIR_EFI_PEER_LIFETIME_OFFSET + sizeof(struct air_efi_peer_lifetime) <= AIR_EFI_PEER_CLONE_OFFSET &&
               AIR_EFI_PEER_CLONE_OFFSET + sizeof(struct air_efi_peer_clone) <= 4096, "Air EFI receipt offsets");

bool air_efi_peer_clone_find(const struct air_efi_peer_prepared *, uint64_t direct_map,
                            const struct limine_memmap_response *, const struct air_efi_peer_lifetime_report *,
                            struct air_efi_peer_clone *);

/* Limine base revision 6. Returns the prepared record in reserved NVS
 * after validating the configuration entry and complete table arena.
 * The result describes bytes across boot. It grants no live authority. */
const struct air_efi_peer_prepared *air_efi_peer_find(const void *system_table, uint64_t direct_map,
                                                      const struct limine_memmap_response *);

#endif
