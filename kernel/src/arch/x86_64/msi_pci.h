#ifndef SRVROS_X86_64_MSI_PCI_H
#define SRVROS_X86_64_MSI_PCI_H
#include <srvros/msi.h>

/* One 64-bit, single-message MSI capability at the head of the list.
 * Prepared remappable address, no subhandle, no vector masking fields.
 * Caller proves the remapper and translation entry before enabling. */
bool msi_switch(struct msi_route *,const struct pci_device *,bool enable);

/* Internal transport. Route and PCI attachment must still match. */
bool pci_claim_msi_switch(struct pci_claim *,const struct msi_route *,const struct pci_device *,
                          uint8_t index,bool enable);
#endif
