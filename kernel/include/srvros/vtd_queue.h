#ifndef SRVROS_VTD_QUEUE_H
#define SRVROS_VTD_QUEUE_H
#include <srvros/vtd_legacy.h>

/* Single-use retirement on an already active, exclusively owned remapper.
 * Requires the original ticket in stable storage, a 4 KiB legacy queue,
 * a fresh 64-byte wait line and a prepared batch that does not wrap.
 * No root/IRTA replacement, queue reset or retry. */
enum vtd_submission { VTD_UNUSED, VTD_CHECKING, VTD_SUBMITTED, VTD_CONFIRMED, VTD_RETAINED, VTD_BLOCKING, VTD_MSI_BLOCKED };
struct vtd_ticket {
    const struct vtd_ticket *self;
    enum vtd_submission state;
    uint64_t last;
    unsigned attempts, polls;
    struct vtd_requester target;
};
struct vtd_job {
    struct vtd_requester target;
    uint64_t root, interrupts, queue, completion, deadline;
    uint32_t token, tail;
};
struct vtd_queue_io {
    void *ctx;
    /* Source fenced, old work stopped, peer reachability and independent
     * exit assured throughout the lease. Zero signals loss, else time. */
    uint64_t (*guard)(void *);
    bool (*read32)(void *, uint32_t offset, uint32_t *);
    /* Compare pinned hardware-visible pages, including all cleared
     * translations, preserved peers, actual descriptors and wait line. */
    bool (*verify)(void *, const struct vtd_job *, const struct vtd_batch *, bool complete);
    bool (*write_tail)(void *, uint32_t tail);
    /* Refresh the CPU view of the named completion word before sampling. */
    bool (*sample)(void *, uint64_t physical, uint32_t *);
};

bool vtd_queue_submit(struct vtd_ticket *, const struct vtd_job *, const struct vtd_queue_io *);

/* Emergency translation denial for a single non-ATS requester.
 * The supervisor owns this live legacy arena, validates its physical
 * binding, unique domain and lack of aliases, and keeps all pages pinned.
 * guard now attests to that independent lease, never to device stop.
 * verify checks the full original image during VTD_CHECKING, then the
 * image with context Present cleared. A remapped MSI additionally
 * requires its matching source-validated IRTE Present cleared and a
 * selective IEC invalidation. publish runs once per changed entry.
 * VTD_MSI_BLOCKED cannot retire a route or release memory. A polled
 * source uses vtd_block_batch, an MSI uses vtd_legacy_batch. */
struct vtd_block {
    volatile uint64_t *arena;
    size_t pages;
    bool (*publish)(void *,uint64_t context_address);
};
bool vtd_block_batch(struct vtd_batch *,const struct vtd_job *);
/* Read-only preflight before granting DMA. verify must expect the
 * original image while the real ticket is still VTD_UNUSED. */
bool vtd_queue_block_ready(const struct vtd_ticket *,const struct vtd_job *,
                           const struct vtd_queue_io *,const struct vtd_block *);
bool vtd_queue_block(struct vtd_ticket *,const struct vtd_job *,const struct vtd_queue_io *,
                     const struct vtd_block *);
#endif
