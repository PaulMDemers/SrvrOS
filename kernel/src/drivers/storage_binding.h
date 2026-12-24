#ifndef SRVROS_STORAGE_BINDING_H
#define SRVROS_STORAGE_BINDING_H
#include <srvros/dma.h>

/* Only a translated-storage build has these entry points. Each driver
 * binds once, before init. The platform must hold the original PCI claim,
 * disable interrupts at the source and fence old traffic before binding. */
struct storage_binding {
    const struct pci_device *device;
    struct dma_domain *domain;
    struct dma_pool *pool;
};
bool ahci_bind_dma(struct storage_binding);
bool xhci_bind_dma(struct storage_binding);
#endif
