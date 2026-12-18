#ifndef SRVROS_INTEL_PEER_PCI_HOLD_H
#define SRVROS_INTEL_PEER_PCI_HOLD_H

#include <stdbool.h>
#include <stdint.h>

#define INTEL_AIR7_2_PCI_FUNCTIONS 26u

struct intel_peer_pci_function {
    uint32_t identity;
    uint16_t requester;
    uint16_t command;
    uint8_t header;
};

enum intel_peer_pci_state {
    INTEL_PEER_PCI_EMPTY,
    INTEL_PEER_PCI_TRANSITION,
    INTEL_PEER_PCI_HELD,
    INTEL_PEER_PCI_RESTORED,
    INTEL_PEER_PCI_REFUSED,
    INTEL_PEER_PCI_RETAINED,
};

struct intel_peer_pci_hold;
struct intel_peer_pci_io {
    void *context;
    /* Guard the original boot lease, its pre-driver window and sole PCI
     * configuration access. The reader uses the full sorted PCI inventory.
     * The comparison and store use only a 16-bit PCI Command transaction. */
    bool (*guard)(void *, const struct intel_peer_pci_hold *);
    bool (*read)(void *, unsigned, struct intel_peer_pci_function *);
    bool (*command)(void *, uint16_t requester, uint16_t before, uint16_t after);
    bool (*restored)(void *, const struct intel_peer_pci_hold *);
    uint64_t (*now)(void *);
    /* Continuous exclusion of LPC-originated memory requests. Its PCI
     * Command bit is read-only and cannot provide this evidence. */
    bool (*lpc_excluded)(void *, const struct intel_peer_pci_hold *);
};

struct intel_peer_pci_hold {
    const struct intel_peer_pci_hold *self;
    struct intel_peer_pci_io io;
    struct intel_peer_pci_function original[INTEL_AIR7_2_PCI_FUNCTIONS];
    uint64_t begin, last, deadline;
    uint32_t stopped, attempted;
    unsigned writes, index;
    enum intel_peer_pci_state state;
    bool acquisition_failed, lpc_checked, lpc_exclusion_missing;
};

/* Read-only Air7,1 identity check. Does not grant a peer hold. */
bool intel_peer_pci_air71_matches(unsigned index, const struct intel_peer_pci_function *function);

/* Sample and recheck the exact inventory without a command or restore callback. */
bool intel_peer_pci_observe(struct intel_peer_pci_hold *, struct intel_peer_pci_io,
                           unsigned function_count, uint64_t deadline, uint32_t *bus_masters,
                           struct intel_peer_pci_function *inventory);

/* Exact Air7,1 inventory, read-only even during reset admission. */
bool intel_peer_pci_observe_air71(struct intel_peer_pci_hold *hold, struct intel_peer_pci_io io,
                           unsigned count, uint64_t deadline, uint32_t *bus_masters,
                           struct intel_peer_pci_function *inventory);

/* Clear bus mastering on the controllable Air peers. Host bridge, IGD and
 * LPC Command are preserved. Require separate LPC exclusion before any
 * write and throughout the hold. Prior traffic still needs a remapper drain. */
bool intel_peer_pci_acquire(struct intel_peer_pci_hold *, struct intel_peer_pci_io,
                           unsigned function_count, uint64_t deadline);
bool intel_peer_pci_check(struct intel_peer_pci_hold *);
/* Revalidate the live owner and deadline between full PCI inventories. */
bool intel_peer_pci_check_owner(struct intel_peer_pci_hold *);
/* Recover a failed acquisition before the remapper has changed. All live
 * Command words must be accounted for and restored within the original deadline. */
bool intel_peer_pci_recover_acquire(struct intel_peer_pci_hold *);
/* The boot owner must independently establish that its include-all remapper
 * has returned to the saved disabled state (or was untouched). */
bool intel_peer_pci_release(struct intel_peer_pci_hold *);

#endif
