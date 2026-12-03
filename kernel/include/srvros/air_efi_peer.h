#ifndef SRVROS_AIR_EFI_PEER_H
#define SRVROS_AIR_EFI_PEER_H

#include <stdint.h>
#include <srvros/intel_dma_observe.h>

#define AIR_EFI_PEER_GUID_LOW 0x4f3b82df4047fba3ull
#define AIR_EFI_PEER_GUID_HIGH 0x1186613c5635f19cull
#define AIR_EFI_PEER_PREPARED_TAG "AIRPRP02"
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

struct limine_memmap_response;

/* Limine base revision 6. Returns the prepared record in reserved NVS
 * after validating the configuration entry and complete table arena.
 * The result describes bytes across boot. It grants no live authority. */
const struct air_efi_peer_prepared *air_efi_peer_find(const void *system_table, uint64_t direct_map,
                                                      const struct limine_memmap_response *);

#endif
