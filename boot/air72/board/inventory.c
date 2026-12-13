/* SPDX-License-Identifier: GPL-2.0-only */
#include <cbmem.h>
#include <device/pci_def.h>
#include <device/pci_ops.h>
#include <soc/pci_devs.h>
#include <soc/systemagent.h>
#include "air72.h"

/* Snapshot only for change detection. Never authorize device access from CBMEM. */
bool air72_inventory(struct air72_bus *bus, bool capture)
{
	for (unsigned fn = 0; fn < 256; ++fn) {
		uint32_t id = pci_read_config32(PCI_DEV(0, fn >> 3, fn & 7), PCI_VENDOR_ID);
		if (capture)
			bus->id[fn] = id;
		else if (bus->id[fn] != id)
			return false;
	}
	return bus->id[0] == 0x16048086 && bus->id[16] == 0x16268086 &&
		bus->id[0xf8] == 0x9cc38086;
}

/* Broadwell's CBMEM allocator writes just below DPR. Check that the
 * decoded top falls in low DRAM and excludes TSEG and both IGD ranges.
 * This profile has no TXT heap and requests an 8 MiB TSEG. */
bool air72_low_memory(void)
{
	const uint32_t low = pci_read_config32(HOST_BRIDGE, TOLUD) & ~1u;
	const uint32_t stolen = pci_read_config32(HOST_BRIDGE, BDSM) & ~1u;
	const uint32_t gtt = pci_read_config32(HOST_BRIDGE, BGSM) & ~1u;
	const uint32_t tseg = pci_read_config32(HOST_BRIDGE, TSEG) & ~1u;
	const uint32_t dpr = pci_read_config32(HOST_BRIDGE, DPR) & ~1u;
	return !((low | stolen | gtt | tseg | dpr) & 0xfffff) &&
		low <= CONFIG_ECAM_MMCONF_BASE_ADDRESS && low >= stolen && stolen >= gtt &&
		gtt > tseg && gtt - tseg == CONFIG_SMM_TSEG_SIZE &&
		tseg >= (1u << 30) && tseg == dpr && cbmem_top() == tseg;
}
