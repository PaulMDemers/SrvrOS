#ifndef SRVROS_MSI_H
#define SRVROS_MSI_H
#include <srvros/vtd_queue.h>

/* CPU0 with interrupts masked, one fixed edge MSI per attached claim.
 * All storage stays live through retirement. The caller establishes
 * exclusive source routing, blocks compatibility delivery, and installs
 * the validated IRTE before enabling the source. No PCI or remapper
 * writes here. The callback must verify and service its own source. */
#define MSI_FIRST 96u
#define MSI_COUNT 16u
struct msi_route { uint64_t generation; };
struct msi_request {
    struct pci_claim *claim;
    struct vtd_requester target;
    const struct vtd_ticket *ticket;
    void *ctx;
    bool (*serve)(void *);
    /* Verify the device fence and retirement of prior work. */
    bool (*stopped)(void *);
};

/* Reserve while the source is disabled, quiesce after source drain,
 * then issue the designated VT-d invalidation and retire. The vector
 * cannot be recycled this boot, even on verified completion. */
bool msi_reserve(struct msi_route *,const struct msi_request *);
bool msi_quiesce(struct msi_route *);
bool msi_retire(struct msi_route *);
bool msi_live(const struct msi_route *);
void msi_dispatch(uint8_t vector);
#endif
