#ifndef PRO112_ROUTE_HOLD_H
#define PRO112_ROUTE_HOLD_H
#include <srvros/pci.h>

/* Only linked into the Pro command-only route diagnostic. No release
 * operation. Protect the software write paths until reset, including
 * after a failed observation. Single boot CPU, no native STA. */
bool pro112_hold_begin(const struct pci_device *port,const struct pci_device *card);
bool pro112_hold_check(const struct pci_device *port,const struct pci_device *card,unsigned phase);
bool pro112_hold_pci_blocked(const struct pci_device *);
bool pro112_hold_irq_blocked(uint32_t gsi);
bool pro112_hold_take(const struct pci_device *);
bool pro112_hold_command(const struct pci_device *,unsigned *writes);
#endif
