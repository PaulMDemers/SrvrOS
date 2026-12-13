#ifndef SRVROS_INTEL_PEER_DMA_CONTROL_H
#define SRVROS_INTEL_PEER_DMA_CONTROL_H

#include <stdbool.h>
#include <stdint.h>

enum intel_peer_dma_state {
    INTEL_PEER_DMA_EMPTY,
    INTEL_PEER_DMA_TRANSITION,
    INTEL_PEER_DMA_ACTIVE,
    INTEL_PEER_DMA_RESTORED,
    INTEL_PEER_DMA_REFUSED,
    INTEL_PEER_DMA_RETAINED,
    INTEL_PEER_DMA_MEMORY_DRAINED,
};

enum intel_peer_dma_stage {
    INTEL_PEER_DMA_ADMIT,
    INTEL_PEER_DMA_ROOT,
    INTEL_PEER_DMA_CONTEXT,
    INTEL_PEER_DMA_IOTLB,
    INTEL_PEER_DMA_ENABLE,
    INTEL_PEER_DMA_VERIFY,
    INTEL_PEER_DMA_DRAIN,
    INTEL_PEER_DMA_DISABLE,
};

struct intel_peer_dma_control;
struct intel_peer_dma_control_io {
    void *ctx;
    /* The original owner must validate its registration, DMAR and exclusive
     * VTDPC0BAR alias, pinned original scanout, and lifetime of the published
     * DMA tables. With quiescent set it must also hold all covered requesters
     * stopped. Otherwise only those backed by the admitted tables may run.
     * For relocation the same guard must cover the exact equivalent pair,
     * both reservations, and the incumbent interrupt table throughout. */
    bool (*guard)(void *, const struct intel_peer_dma_control *, bool quiescent);
    bool (*read)(void *, uint32_t offset, uint32_t *value);
    bool (*write)(void *, uint32_t offset, uint32_t value);
    uint64_t (*now)(void *);
};

struct intel_peer_dma_control {
    const struct intel_peer_dma_control *self;
    struct intel_peer_dma_control_io io;
    uint64_t original_root, root, original_irta;
    uint64_t deadline, first, last, drained_root, drained_irta;
    unsigned writes;
    enum intel_peer_dma_state state;
    enum intel_peer_dma_stage stage;
    bool quiescent, identity, boot_handoff, equivalent;
};

/* One global DR/DW request with the Air peer remapper still disabled.
 * No table replacement, requester exclusion or peer BAR completion.
 * The caller owns the register page and holds the originating engine
 * preparation throughout. An uncertain store consumes the object. */
bool intel_peer_dma_drain_disabled(struct intel_peer_dma_control *, struct intel_peer_dma_control_io,
                                   uint64_t deadline);

/* Exact Air include-all DRHD. The caller independently owns and has made
 * all new table pages visible to this noncoherent remapper before entry.
 * Zero-init and consume the original object once. Deadlines are absolute.
 * Retained state keeps device exclusion, registers and table pages owned. */
bool intel_peer_dma_enable(struct intel_peer_dma_control *, struct intel_peer_dma_control_io,
                           uint64_t original_root, uint64_t new_root, uint64_t deadline);

/* Run the same root transition without requesting a PCI quiescence lease.
 * The caller must preserve the identity view for every live peer throughout
 * the transition except for the exclusively owned ranges it is withholding.
 * The same guard must cover the root, table lifetime and restoration. */
bool intel_peer_dma_enable_identity(struct intel_peer_dma_control *, struct intel_peer_dma_control_io,
                                    uint64_t original_root, uint64_t new_root, uint64_t deadline);

/* Take over an identity root that the earlier boot owner already enabled.
 * The caller must verify the same-boot record, marked NVS, immutable table
 * contents and exclusive writer handoff before granting the guard. The
 * previous root and IRTA must stay reserved. This does no MMIO stores and
 * cannot establish retirement at a peer destination or on the GPU. */
bool intel_peer_dma_adopt_identity(struct intel_peer_dma_control *, struct intel_peer_dma_control_io,
                                   uint64_t original_root, uint64_t original_irta, uint64_t live_root,
                                   uint64_t deadline);

/* Replace an enabled Air firmware root with a verified equivalent copy.
 * Keep both translation and interrupt remapping enabled. The caller
 * verifies equivalent mappings and table visibility under the guard.
 * This transition does not close requesters or retire peer-destination
 * writes. Retain both sets of tables on an uncertain transition. */
bool intel_peer_dma_relocate(struct intel_peer_dma_control *, struct intel_peer_dma_control_io,
                             uint64_t original_root, uint64_t original_irta, uint64_t clone_root,
                             uint64_t deadline);

/* Recheck the live translation/root state under the same owner's guard. */
bool intel_peer_dma_active(struct intel_peer_dma_control *, uint64_t deadline);

/* Single extra global read/write drain on a freshly enabled Air identity
 * root. System memory only. No peer-destination or GT completion credit. */
bool intel_peer_dma_drain_memory(struct intel_peer_dma_control *, uint64_t irta);

/* One final system-memory drain before preparing private command pages.
 * Requires the preceding drain under the same root and interrupt table. */
bool intel_peer_dma_drain_commands(struct intel_peer_dma_control *, uint64_t irta);

/* After preparing the render image. Same enabled root and IRTA, once
 * after drain_commands. Does not drain writes to device registers. */
bool intel_peer_dma_drain_render(struct intel_peer_dma_control *, uint64_t irta);

/* Drain while translation is active and restore the previous root.
 * Confined roots require the requester quiescence lease again. An identity
 * root requires the same live identity-view guard through restoration.
 * Equivalent roots restore the predecessor with translation still enabled. */
bool intel_peer_dma_restore(struct intel_peer_dma_control *, uint64_t deadline);

#endif
