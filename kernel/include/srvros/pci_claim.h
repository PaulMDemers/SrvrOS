#ifndef SRVROS_PCI_CLAIM_H
#define SRVROS_PCI_CLAIM_H

#include <srvros/pci.h>

/* Segment zero. Reserve a requester and up to seven explicitly identified
 * peers/bridges atomically against public configuration writes and rescan.
 * Keep the original zero-initialized handle in stable kernel storage.
 * This is software exclusion only. It neither stops a DMA engine nor
 * establishes firmware release, BAR ownership or interrupt containment. */
#define PCI_CLAIM_MEMBERS 8
struct pci_claim { uint64_t generation; };

enum pci_claim_state {
    PCI_UNCLAIMED, PCI_CLAIMED, PCI_ATTACHED, PCI_QUARANTINED
};

bool pci_claim_open(struct pci_claim *, const struct pci_device *const members[], unsigned count);
enum pci_claim_state pci_claim_state(const struct pci_claim *);
bool pci_claim_requester(const struct pci_claim *, uint16_t *requester);
/* Release is possible only before attachment or after a verified detach.
 * Quarantine retains the entire group until a new boot. */
bool pci_claim_release(struct pci_claim *);
bool pci_claim_quarantine(struct pci_claim *);

#endif
