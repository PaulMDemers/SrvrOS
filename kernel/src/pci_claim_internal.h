#ifndef SRVROS_PCI_CLAIM_INTERNAL_H
#define SRVROS_PCI_CLAIM_INTERNAL_H
#include <srvros/pci_claim.h>

/* Private to the kernel DMA broker. A provider must keep its original
 * binding alive and retain exclusion on any uncertain completion. */
struct dma_domain;
/* Optional single-use domain reservation around a longer driver session.
 * Keep the group claimed before DMA opens and after it detaches. */
bool pci_claim_pin_domain(struct pci_claim *,const struct dma_domain *);
bool pci_claim_unpin_domain(struct pci_claim *,const struct dma_domain *);
bool pci_claim_pair(const struct pci_claim *,const struct pci_device *,const struct pci_device *);
bool pci_claim_attach(struct pci_claim *, const struct dma_domain *);
bool pci_claim_bound(const struct pci_claim *, const struct dma_domain *);
/* MSI teardown and mapping removal are ordered in both directions. */
enum dma_msi_step { DMA_MSI_RESERVE, DMA_MSI_SERVICE, DMA_MSI_ENABLE, DMA_MSI_QUIESCE, DMA_MSI_RETIRE };
bool dma_msi_ready(const struct pci_claim *, enum dma_msi_step);
bool pci_claim_irq_released(const struct pci_claim *, const struct dma_domain *);
bool pci_claim_detach(struct pci_claim *, const struct dma_domain *);
bool pci_claim_master(struct pci_claim *, const struct dma_domain *, const struct pci_device *, bool enable);
bool pci_claim_cutoff(struct pci_claim *,const struct dma_domain *,const struct pci_device *,
                      uint64_t epoch,uint16_t source,uint32_t identity);
struct msi_route;
struct watch_target;
struct vtd_requester;
bool pci_claim_pin_msi(struct pci_claim *,const struct msi_route *,const struct vtd_requester *);
bool pci_claim_matches_watch(const struct pci_claim *,const struct watch_target *);
bool pci_claim_unpin_msi(struct pci_claim *, const struct msi_route *);
#endif
