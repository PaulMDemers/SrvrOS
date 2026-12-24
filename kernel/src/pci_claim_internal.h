#ifndef SRVROS_PCI_CLAIM_INTERNAL_H
#define SRVROS_PCI_CLAIM_INTERNAL_H
#include <srvros/pci_claim.h>

/* Private to the kernel DMA broker. A provider must keep its original
 * binding alive and retain exclusion on any uncertain completion. */
struct dma_domain;
bool pci_claim_attach(struct pci_claim *, const struct dma_domain *);
bool pci_claim_bound(const struct pci_claim *, const struct dma_domain *);
bool pci_claim_detach(struct pci_claim *, const struct dma_domain *);
#endif
