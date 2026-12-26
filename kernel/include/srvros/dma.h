#ifndef SRVROS_DMA_H
#define SRVROS_DMA_H

#include <srvros/pci_claim.h>

/* CPU0 synchronous broker. Handles start zeroed, are address-bound and
 * remain stable through teardown. Each allocation owns whole, newly zeroed
 * pages. No arbitrary physical ranges or implicit identity mappings. */
struct dma_domain { uint64_t generation; };
struct dma_buffer { uint64_t generation; };
enum dma_direction { DMA_TO_DEVICE=1, DMA_FROM_DEVICE=2, DMA_BIDIRECTIONAL=3 };
enum dma_state { DMA_CLOSED, DMA_BUSY, DMA_SETUP, DMA_RUNNING, DMA_DRAINED, DMA_QUARANTINED, DMA_SEALED };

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
    /* Optional. Establish DMA coherence for a whole pool. The platform
     * must separately guarantee visibility of remapping structures. */
    bool (*share)(void *, const struct dma_mapping *);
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
/* Close admission irreversibly. A previously admitted callback may still
 * be running (DMA_BUSY). Keep mappings, IRQ service and completion paths
 * alive until drain. Drain also closes admission on entry. */
bool dma_domain_seal(struct dma_domain *);
bool dma_domain_pending(const struct dma_domain *, unsigned *count);
bool dma_domain_drain(struct dma_domain *);
bool dma_domain_close(struct dma_domain *);
bool dma_domain_quarantine(struct dma_domain *);

/* Independent, CPU0-only terminal stop. Arm before start, with stable
 * supervisor storage outside the driver's DMA arena. On loss of the
 * client, trip from the supervisor or the failure path. Neither callback
 * can call the client. Both must be bounded with IRQs masked. block must
 * revoke this requester in the independently owned remapper and confirm
 * invalidation. When a watch is already bound, block MUST be null.
 * The AP alone owns the remapper. CPU0 retains a PCI-only stop, even
 * after an AP trap. config_owned proves a separate, continuous PCI lease,
 * including topology, identity, access bounds and recovery. Denial means
 * no config access. A trip never drains, releases or re-enables anything. */
struct dma_cutoff_ops {
    void *ctx;
    bool (*block)(void *,uint16_t source);
    bool (*config_owned)(void *,uint16_t source);
};
struct dma_cutoff {
    uint64_t generation;
    bool attempted,blocked,fenced;
};
bool dma_cutoff_arm(struct dma_domain *,struct dma_cutoff *,const struct pci_device *,
                    const struct dma_cutoff_ops *);
/* True only on the first trip with at least one confirmed barrier. */
bool dma_cutoff_trip(struct dma_cutoff *);

/* CPU0 cooperative timeout recovery. Begin once on the original armed
 * cutoff. Seal admission immediately. Use a bounded, independent,
 * nonzero monotonic clock and an absolute deadline in its units.
 * Poll from the owner, allowing IRQ service between calls. Pass ready
 * only when the provider can drain without waiting for an interrupt.
 * Drain may account for final tickets, but MUST return all of them.
 * Retire any dedicated MSI after drain. Never touch a shared peer's
 * route. The poll budget also bounds a frozen clock.
 *
 * DRAINED permits the usual sync, verified unmap and detach sequence.
 * RETAINED is terminal even if a barrier succeeded. INVALID rejects a
 * stale handle or protocol error. Neither authorizes reclamation. */
enum dma_recovery_result {
    DMA_RECOVERY_INVALID, DMA_RECOVERY_WAIT, DMA_RECOVERY_DRAINED, DMA_RECOVERY_RETAINED
};
enum dma_recovery_result dma_recovery_begin(struct dma_cutoff *,uint64_t (*clock)(void),
                                            uint64_t deadline,unsigned polls);
enum dma_recovery_result dma_recovery_poll(struct dma_cutoff *,bool ready);

/* CPU0 attaches an already active AP watch after setup, before start.
 * Binding freezes the mapping set. The platform must reserve a separate
 * revocation path and continuously pin its mappings. Only the broker may
 * request closure, after verified drain. Wait for WATCH_DONE
 * before unmapping. Failure retains the whole claim until reset. */
struct device_watch;
bool dma_watch_bind(struct dma_domain *,struct device_watch *);
bool dma_watch_close(struct dma_domain *);

/* Map only in setup, using page-aligned IOVA and length. The CPU owns
 * the buffer until sync_for_device. Only access the returned CPU pointer
 * while CPU-owned. Unmap after drain, CPU sync and MSI retirement. */
bool dma_alloc_buffer(struct dma_domain *, struct dma_buffer *, uint64_t iova,
                      uint64_t bytes, enum dma_direction);
void *dma_cpu_address(struct dma_domain *, const struct dma_buffer *);
bool dma_sync_for_device(struct dma_domain *, const struct dma_buffer *);
bool dma_sync_for_cpu(struct dma_domain *, const struct dma_buffer *);
bool dma_unmap_buffer(struct dma_domain *, struct dma_buffer *);

/* CPU0, up to DMA_REQUEST_LIMIT disjoint device-owned ranges per domain.
 * Offset is relative to the mapping, including for an assigned pool span.
 * Drivers must publish every covered operation through this call. The
 * broker cannot see raw doorbells, firmware work or other bus masters.
 * The bounded callback runs with IRQs masked after reservation. Save the
 * ticket in driver-owned storage before ringing the doorbell. Never retain
 * the request pointer. A false callback result quarantines the domain.
 * Complete exactly once after verifying hardware completion, including
 * from the IRQ handler during drain. A ticket does not replace CPU sync,
 * interrupt retirement, or the provider's independent hardware drain. */
#define DMA_REQUEST_LIMIT 64
struct dma_request {
    uint64_t ticket, iova, bytes;
    enum dma_direction direction;
};
typedef bool (*dma_publish_fn)(void *ctx, const struct dma_request *request);
bool dma_submit(struct dma_domain *, const struct dma_buffer *, uint64_t offset,
                uint64_t bytes, enum dma_direction, dma_publish_fn publish, void *ctx);
bool dma_complete(struct dma_domain *, uint64_t ticket);

/* Persistent controller structures such as rings. The entire pool is
 * assigned to one device. Never place credentials or unrelated data in
 * unused space. Only share a structure while its controller protocol
 * permits CPU access. Drivers still own ordering at publication and
 * completion. Suballocations grow monotonically and cannot be recycled
 * individually. The whole pool is returned only after verified drain. */
struct dma_pool { struct dma_buffer backing; };
struct dma_span { uint64_t iova, bytes; void *cpu; };
bool dma_pool_open(struct dma_domain *,struct dma_pool *,uint64_t iova,uint64_t bytes,
                   enum dma_direction);
bool dma_pool_matches(struct dma_domain *,const struct dma_pool *,const struct pci_device *,
                      enum dma_direction,enum dma_state);
bool dma_pool_take(struct dma_domain *,struct dma_pool *,uint64_t pages,struct dma_span *);
void *dma_pool_address(struct dma_domain *,const struct dma_pool *,uint64_t iova,uint64_t bytes);
bool dma_pool_close(struct dma_domain *,struct dma_pool *);

#endif
