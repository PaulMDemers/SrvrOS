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
#ifdef SRVROS_PRO112_PEERHOLD
bool pro112_peer_fail(void);
void pro112_peer_after_usb(void);
void pro112_peer_report_failure(void);
bool pro112_peer_start(const struct pci_device *const *, unsigned);
bool pro112_peer_snapshot(unsigned);
bool pro112_peer_skip(const struct pci_device *, uint8_t, uint16_t);
bool pro112_census_read(const struct pci_device *, unsigned, uint32_t *);
#endif
#endif
