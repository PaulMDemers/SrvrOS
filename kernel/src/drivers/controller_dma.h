#ifndef SRVROS_CONTROLLER_DMA_H
#define SRVROS_CONTROLLER_DMA_H

/* Driver fields suffixed _phys are controller addresses. Only legacy
 * builds use the same number as a CPU physical address. Keep the
 * conversion here, including for scratchpads and optional USB clients. */
#ifdef SRVROS_PRO112_USBPLAN
#include "../../diagnostics/pro112_usb_plan.h"
#define controller_page() pro112_usb_pages(1)
#define controller_pages(n) pro112_usb_pages(n)
#define controller_cpu(address) pmm_phys_to_virt(address)
#define controller_drop(address) pro112_usb_drop(address,1)
#define controller_drop_range(address,count) pro112_usb_drop(address,count)
#elif !defined(SRVROS_TRANSLATED_STORAGE)
#define controller_pages(n) pmm_alloc_frames_tagged((n),PMM_FRAME_DMA)
#define controller_page() pmm_alloc_frame_tagged(PMM_FRAME_DMA)
#define controller_cpu(address) pmm_phys_to_virt(address)
#define controller_drop(address) pmm_free_frame(address)
#define controller_drop_range(address,count) pmm_free_frame_range(address,count)
#else
#include "storage_binding.h"
static struct storage_binding binding;

static bool controller_ready(const struct pci_device *device,enum dma_state state) {
    return device && device==binding.device &&
           dma_pool_matches(binding.domain,binding.pool,device,DMA_BIDIRECTIONAL,state) &&
           pci_read_config16(device,4)==(state==DMA_SETUP ? 0x402 : 0x406);
}

bool CONTROLLER_BIND(struct storage_binding proposed) {
    if (binding.device || !proposed.device) return false;
    binding=proposed;
    return controller_ready(binding.device,DMA_SETUP);
}

static bool controller_start(void) {
    return controller_ready(binding.device,DMA_SETUP) && dma_domain_start(binding.domain) &&
           controller_ready(binding.device,DMA_RUNNING);
}

static inline uint64_t controller_pages(uint64_t pages) {
    struct dma_span span;
    if (!dma_pool_take(binding.domain,binding.pool,pages,&span)) return 0;
    return span.iova;
}

static inline uint64_t controller_page(void) { return controller_pages(1); }

static inline void *controller_cpu(uint64_t address) {
    return dma_pool_address(binding.domain,binding.pool,address,PMM_FRAME_SIZE);
}

/* Keep discarded slices mapped and unavailable for subsequent allocations
 * until controller-wide drain, unmap and invalidation. They must never be
 * sent to the physical page allocator as IOVAs. */
static inline void controller_drop_range(uint64_t address,uint64_t count) {
    if (!count || count>UINT64_MAX/PMM_FRAME_SIZE ||
        !dma_pool_address(binding.domain,binding.pool,address,count*PMM_FRAME_SIZE))
        dma_domain_quarantine(binding.domain);
}
static inline void controller_drop(uint64_t address) { controller_drop_range(address,1); }
#endif
#endif
