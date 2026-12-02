#ifndef SRVROS_AIR_EFI_PEER_H
#define SRVROS_AIR_EFI_PEER_H

#include <stdint.h>

#define AIR_EFI_PEER_GUID_LOW 0x4f3b82df4047fba3ull
#define AIR_EFI_PEER_GUID_HIGH 0x1186613c5635f19cull
#define AIR_EFI_PEER_PREPARED_TAG "AIRPRP01"
#define AIR_EFI_PEER_TABLE_PAGES 16u
#define AIR_EFI_PEER_TABLE_LIMIT 0x10000000u

struct air_efi_peer_incumbent {
    uint64_t unit, root, irta;
};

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
