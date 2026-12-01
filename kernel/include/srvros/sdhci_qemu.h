#ifndef SRVROS_SDHCI_QEMU_H
#define SRVROS_SDHCI_QEMU_H

#include <stdbool.h>
#include <stdint.h>

/* Explicit monitor-only QEMU device path. A successful attach registers the
 * read-only whole-card device sd0; filesystem mounting is a separate action.
 * One attach attempt per boot. No live rebind or hotplug support. */
bool sdhci_qemu_attach(void);
/* Refuses while any overlapping block claim exists. A successful detach marks
 * sd0 offline and permanently retires this boot's device. */
bool sdhci_qemu_detach(void);
void sdhci_qemu_read(uint32_t lba);
#endif
