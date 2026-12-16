#ifndef SRVROS_INTEL_PEER_DMA_TABLES_H
#define SRVROS_INTEL_PEER_DMA_TABLES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define INTEL_PEER_DMA_READ  1u
#define INTEL_PEER_DMA_WRITE 2u

struct intel_peer_dma_span {
    uint64_t begin;
    uint64_t end; /* Exclusive. */
    uint16_t requester; /* Bus in the high byte, PCI devfn in the low byte. */
    uint8_t access;
};

struct intel_peer_dma_layout {
    uint64_t *arena;
    uint64_t arena_physical;
    size_t arena_pages;
    uint64_t scanout_begin;
    uint64_t scanout_end;
};

/* Encode unpublished Air7,2 legacy root, context and second-level pages.
 * The caller owns the entire contiguous arena and has verified that it and
 * each span are ordinary reserved RAM. Spans are sorted by physical address
 * and disjoint. An empty list builds a root that admits no requester and
 * allows both scanout bounds to be zero.
 * Arena contents and inputs must be separate. Graphics has its
 * own DRHD and is excluded. Return the used page count, with the root at page
 * zero. A failed construction clears all the pages it touched. Once published,
 * only the live remapper owner may retire or change these pages. */
size_t intel_peer_dma_build(const struct intel_peer_dma_layout *,
                            const struct intel_peer_dma_span *, size_t span_count);

/* Build an unpublished legacy root for the Air's include-all unit. Every
 * requester except the separately routed graphics function sees identity
 * translation below the platform's 39-bit address limit. The interrupt
 * destination range, the complete arena and the private RAM span are absent.
 * The inherited scanout span must be disjoint from the arena and private RAM.
 * Requires a four-level walk and 2 MiB/1 GiB leaves. As with the confined
 * builder, only the caller's exclusively owned RAM is written. A successful
 * encoding does not establish that a live root transition is safe. */
size_t intel_peer_dma_build_identity(const struct intel_peer_dma_layout *,
                                     uint64_t private_begin, uint64_t private_end);

/* Air7,2 identity root with the captured graphics register/GGTT and
 * framebuffer BARs omitted as well. The caller must verify that both
 * hardware resources still match the Air layout. This constrains new
 * requests through this remapper, independent of any retirement proof. */
size_t intel_peer_dma_build_display_identity(const struct intel_peer_dma_layout *,
                                             uint64_t private_begin, uint64_t private_end);

/* EFI owner preparation for the exact Air7,2 pinned Pipe A image. Also
 * omit the entire graphics RMRR from the peer root, so both scanout buffers
 * and the graphics table backing are unreachable by new peer requests. */
size_t intel_peer_dma_build_air_boot_identity(const struct intel_peer_dma_layout *,
                                              uint64_t private_begin, uint64_t private_end);

#define AIR_OPREGION_ASLS 0x8ad03190u
/* Exact Air frame plus adjacent private render image. */
size_t intel_peer_dma_build_air_render_identity(const struct intel_peer_dma_layout *,
                                                uint64_t private_begin, uint64_t private_end);
bool intel_peer_dma_check_air_render(const uint64_t *, uint64_t physical,
                                    size_t used, uint64_t private_begin);
#define AIR_OPREGION_START 0x8ad03000ull
#define AIR_OPREGION_PAGES 3u
size_t intel_peer_dma_build_air_mailbox_identity(const struct intel_peer_dma_layout *,
                                                 uint64_t private_begin, uint64_t private_end);
size_t intel_peer_dma_build_air_proxy_identity(const struct intel_peer_dma_layout *,
                                               uint64_t private_begin, uint64_t private_end);
/* Independently decode the complete 16-page Air mailbox arena. The caller
 * supplies stable, cache-synchronized memory. No hardware completion implied. */
bool intel_peer_dma_check_air_mailbox(const uint64_t *arena, uint64_t physical,
                                     size_t used, uint64_t private_begin);
/* Air reset trial. Exclude the EFI command image and the full graphics RMRR. */
size_t intel_peer_dma_build_air_seed_identity(const struct intel_peer_dma_layout *layout, uint64_t ram,
                                             uint64_t firmware, uint64_t interrupt);
bool intel_peer_dma_check_air_seed(const uint64_t *arena, uint64_t physical, size_t used, uint64_t ram,
                                             uint64_t firmware, uint64_t interrupt);

/* Same owner and table budget, plus 32 private render pages after the 19 EFI command pages. */
size_t intel_peer_dma_build_air_fresh_identity(const struct intel_peer_dma_layout *layout, uint64_t ram,
                                             uint64_t firmware, uint64_t interrupt);
bool intel_peer_dma_check_air_fresh(const uint64_t *arena, uint64_t physical, size_t used, uint64_t ram,
                                             uint64_t firmware, uint64_t interrupt);
/* Split both ends of the extra DMA hole, including 1 GiB crossings. */
#define AIR_SCANOUT_TABLE_PAGES 20u
/* Also deny AIR_BOOT_SCANOUT_PAGES immediately following these tables. */
size_t intel_peer_dma_build_air_scanout_identity(const struct intel_peer_dma_layout *layout, uint64_t ram,
                                             uint64_t firmware, uint64_t interrupt);
bool intel_peer_dma_check_air_scanout(const uint64_t *arena, uint64_t physical, size_t used, uint64_t ram,
                                             uint64_t firmware, uint64_t interrupt);
/* Separate fixed span for the Air7,1 primary, including its fetch tail. */
size_t intel_peer_dma_build_air71_scanout_identity(const struct intel_peer_dma_layout *, uint64_t ram,
                                                   uint64_t firmware, uint64_t interrupt);
bool intel_peer_dma_check_air71_scanout(const uint64_t *, uint64_t physical, size_t used, uint64_t ram,
                                     uint64_t firmware, uint64_t interrupt);
#endif
