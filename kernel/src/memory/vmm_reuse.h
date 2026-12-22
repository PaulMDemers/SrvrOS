#pragma once
#include <srvros/vmm.h>

/* Internal xAPIC protocol. CPU0 owns removals and retries. Remote CPUs
 * run with IF clear and untagged CR3. Only the synthetic SMP guest
 * supplies an interrupt transport. Never wait with a writer lock held. */
struct vmm_invalidation {
    uint64_t sequence, root, generation, address, frame, waiting;
};
bool vmm_tlb_online(void);
bool vmm_tlb_enter(uint64_t root, uint64_t generation);
bool vmm_tlb_depart(uint64_t root, uint64_t generation);
bool vmm_tlb_offline(void);
bool vmm_tlb_pending(struct vmm_invalidation *out);
bool vmm_tlb_flush(uint64_t sequence);

/* Exclusive caller-owned non-global 4 KiB leaf. Keep the mapping record
 * and tagged frame on BUSY. Deliver the pending sequence to every CPU
 * in waiting, then retry the identical removal. Only RETIRED transfers
 * release authority. Shadow aliases and DMA must be excluded by caller. */
enum vmm_retirement vmm_try_unmap_shared_page(uint64_t va, uint64_t expected);
