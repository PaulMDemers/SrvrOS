#ifndef PRO112_USB_DMA_H
#define PRO112_USB_DMA_H
#include <stdbool.h>
#include <stdint.h>

struct pci_device;
struct pro112_dma_result {
    uint64_t us,ticks;
    unsigned writes,samples,fault;
};
bool pro112_dma_once(struct pro112_dma_result *out);
bool pro112_dma_take(const struct pci_device *d);
bool pro112_dma_disable(const struct pci_device *d, unsigned *writes);
bool pro112_dma_fenced(void);
bool pro112_dma_intact(const struct pci_device *d);
#endif
