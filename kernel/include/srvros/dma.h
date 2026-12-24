#ifndef SRVROS_DMA_H
#define SRVROS_DMA_H

#include <srvros/pci_claim.h>

/* CPU0 synchronous broker. Handles start zeroed, are address-bound and
 * remain stable through teardown. Each allocation owns whole, newly zeroed
 * pages. No arbitrary physical ranges or implicit identity mappings. */
struct dma_domain { uint64_t generation; };
struct dma_buffer { uint64_t generation; };
enum dma_direction { DMA_TO_DEVICE=1, DMA_FROM_DEVICE=2, DMA_BIDIRECTIONAL=3 };
enum dma_state { DMA_CLOSED, DMA_BUSY, DMA_SETUP, DMA_RUNNING, DMA_DRAINED, DMA_QUARANTINED };

struct dma_mapping {
    uint64_t physical, iova, bytes;
    enum dma_direction direction;
};

/* Trusted platform provider, one context per requester. Guard must hold
 * continuously across callbacks, including inherited-work exclusion,
 * interrupt ownership, table visibility and protection against other
 * writers. Attach leaves DMA stopped with no mappings. Start is the only
 * opportunity to enable the requester. Drain stops submission, retires
 * device work and interrupts and keeps the fence through detach. Sync for
 * CPU includes verification that the buffer has been returned. Unmap and
 * detach include completed invalidation. Failure retains the entire claim.
 * Callbacks are bounded by the provider. A software deadline alone cannot
 * provide an independent exit from a stalled hardware access. */
struct dma_provider {
    void *ctx;
    bool (*guard)(void *, uint16_t requester);
    bool (*attach)(void *, uint16_t requester);
    bool (*map)(void *, const struct dma_mapping *);
    bool (*sync)(void *, const struct dma_mapping *, bool for_device);
    bool (*start)(void *);
    bool (*drain)(void *);
    bool (*unmap)(void *, const struct dma_mapping *);
    bool (*detach)(void *);
};

bool dma_domain_open(struct dma_domain *, struct pci_claim *, const struct dma_provider *, unsigned address_bits);
enum dma_state dma_domain_state(const struct dma_domain *);
/* Optional final Command change inside the synchronous start/drain
 * callback with IRQs masked throughout the transition. The only allowed
 * transition is 0402 <-> 0406 on the original
 * enumerated endpoint. A grant through this path requires a matching
 * disable before drain can succeed. The provider owns engine/IRQ order. */
bool dma_provider_master(struct dma_domain *, const struct pci_device *, bool enable);
bool dma_domain_start(struct dma_domain *);
bool dma_domain_drain(struct dma_domain *);
bool dma_domain_close(struct dma_domain *);
bool dma_domain_quarantine(struct dma_domain *);

/* Map only in setup, using page-aligned IOVA and length. The CPU owns
 * the buffer until sync_for_device. Only access the returned CPU pointer
 * while CPU-owned. Unmap after drain and CPU sync. */
bool dma_alloc_buffer(struct dma_domain *, struct dma_buffer *, uint64_t iova,
                      uint64_t bytes, enum dma_direction);
void *dma_cpu_address(struct dma_domain *, const struct dma_buffer *);
bool dma_sync_for_device(struct dma_domain *, const struct dma_buffer *);
bool dma_sync_for_cpu(struct dma_domain *, const struct dma_buffer *);
bool dma_unmap_buffer(struct dma_domain *, struct dma_buffer *);

#endif
