#ifndef SRVROS_INTEL_PEER_DMA_TABLES_H
#define SRVROS_INTEL_PEER_DMA_TABLES_H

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

#endif
