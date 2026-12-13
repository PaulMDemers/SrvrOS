/* SPDX-License-Identifier: GPL-2.0-only */
/* Entered from exit_car.S, on the new DRAM stack. This development
 * endpoint has no generic PCI enumeration, option ROM or GOP path. */
#include <main_decl.h>
#include <arch/io.h>
#include <halt.h>
#include <cbmem.h>
#include <srvros/display_access.h>
#include <srvros/intel_boot_claim.h>
#include "air72.h"

static uint32_t igd(unsigned offset)
{
	outl(0x80001000u | offset, 0xcf8);
	return inl(0xcfc);
}

static struct pci_device display(void)
{
	uint32_t id = igd(0), rev = igd(8);
	struct pci_device d = {
		.device = 2, .vendor_id = id, .device_id = id >> 16,
		.class_code = rev >> 24, .subclass = rev >> 16,
		.prog_if = rev >> 8, .revision = rev, .header_type = igd(12) >> 16
	};
	for (unsigned i = 0; i < 6; ++i)
		d.bar[i] = igd(16 + i * 4);
	if (id != 0x16268086 || rev != 0x03000009 || d.header_type ||
	    d.bar[0] != 4 || d.bar[1] || d.bar[2] != 12 || d.bar[3] ||
	    d.bar[4] != 1 || d.bar[5] || igd(0x30) || (igd(4) & 7))
		halt();
	return d;
}

/* Keep a single diagnostic result in DRAM. No consumer may use this
 * word as firmware exclusion, a DMA receipt or authority to submit. */
static volatile uint32_t checkpoint;
static struct display_access_token lease;
void main(void)
{
	const unsigned count = air72_census();
	if (air72_straps() != AIR72_MICRON_8G || !air72_low_memory() || cbmem_initialize())
		halt();
	const struct cbmem_entry *entry = cbmem_entry_find(AIR72_BUS_ID);
	if (!entry || cbmem_entry_size(entry) != sizeof(struct air72_bus))
		halt();
	struct air72_bus *before = cbmem_entry_start(entry);
	if (!before || !air72_inventory(before, false) ||
	    !air72_training_sample(air72_mrc_revision()) ||
	    !intel_boot_select(INTEL_BOOT_OBSERVER) ||
	    !display_access_acquire(0x4149523732ull, &lease) || !display_access_pin(&lease))
		halt();
	struct pci_device first = display();
	if (!intel_boot_claim(INTEL_BOOT_OBSERVER, &first) || air72_census() != count)
		halt();
	struct pci_device last = display();
	if (intel_boot_check(INTEL_BOOT_OBSERVER, &last) && display_access_pinned(&lease) &&
	    !display_access_allowed() && !(igd(4) & 7) &&
	    air72_straps() == AIR72_MICRON_8G && air72_inventory(before, false) &&
	    air72_census() == count)
		checkpoint = 0x41495237;
	halt();
}
