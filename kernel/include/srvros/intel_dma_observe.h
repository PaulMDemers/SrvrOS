#ifndef SRVROS_INTEL_DMA_OBSERVE_H
#define SRVROS_INTEL_DMA_OBSERVE_H
#include <stdbool.h>
#include <stdint.h>
#define INTEL_DMA_TABLE_BYTES 136u
#define INTEL_DMA_DMAR_HASH 0x722775ad66626863ull
/* Air7,2 segment 0 graphics RMRR from the exact DMAR above. */
#define INTEL_DMA_RMRR_BEGIN 0x8b800000ull
#define INTEL_DMA_RMRR_END 0x90000000ull
#define INTEL_DMA_AIR_PEER_UNIT 0xfed91000ull
static inline bool intel_dma_ordinary_low_page(uint64_t physical)
{
    return physical && !(physical & 4095u) && physical < 0x100000000ull &&
           (physical < INTEL_DMA_RMRR_BEGIN || physical >= INTEL_DMA_RMRR_END);
}
enum intel_dma_status {DMA_REFUSED, DMA_TABLE, DMA_ACCESS, DMA_MAP, DMA_READ, DMA_CLOCK, DMA_CHANGED, DMA_RETAINED, DMA_OBSERVED};
struct intel_dma_topology {uint64_t hash, unit, other_unit, reserved_base, reserved_end;};
struct intel_dma_sample {
    uint64_t begin_us, end_us, cap, ecap, root;
    uint32_t version, before, after, reads;
};
struct intel_dma_protection_sample {
    uint64_t high_base, high_limit;
    uint32_t status_before, status_after, enable_before, enable_after;
    uint32_t low_base, low_limit, reads;
};
struct intel_dma_result {
    uint32_t status, maps, retained;
    struct intel_dma_topology topology;
    struct intel_dma_sample sample[2];
};
/* Exact captured topology, but no ownership inference. The native adapter also
 * pins the complete firmware-table hash and independently gates MMIO resources. */
bool intel_dma_table(const uint8_t *, uint32_t, struct intel_dma_topology *);
struct intel_dma_io {
    void *ctx;
    bool (*guard)(void *);
    bool (*map)(void *, uint64_t);
    bool (*unmap)(void *);
    bool (*read)(void *, uint32_t, uint32_t *);
    uint64_t (*now)(void *);
};
/* Read the fixed register packet from an already admitted mapping. */
bool intel_dma_read_endpoint(struct intel_dma_sample *, const struct intel_dma_io *);
/* Sample the Broadwell include-all unit with its admitted read-only alias.
 * The endpoint identifies the observed layout and brackets GSTS. */
bool intel_dma_read_protection(struct intel_dma_protection_sample *,
                               const struct intel_dma_sample *, const struct intel_dma_io *);
bool intel_dma_observe(struct intel_dma_result *, const struct intel_dma_topology *, const struct intel_dma_io *);
bool intel_dma_air_peer_resource(void);
void intel_dma_probe_boot(void);
bool intel_dma_probe_report(void);
#endif
