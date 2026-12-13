/* SPDX-License-Identifier: GPL-2.0-only */
#include <arch/romstage.h>
#include <cbfs.h>
#include <cbmem.h>
#include <console/console.h>
#include <cpu/intel/microcode.h>
#include <cpu/intel/haswell/haswell.h>
#include <device/pci_ops.h>
#include <romstage_handoff.h>
#include <soc/lpc.h>
#include <soc/pci_devs.h>
#include <soc/pei_wrapper.h>
#include <soc/pm.h>
#include <soc/romstage.h>
#include <soc/systemagent.h>
#include <southbridge/intel/lynxpoint/me.h>
#include "air72.h"
#include "memory.h"

const struct usb2_port_setting mainboard_usb2_ports[MAX_USB2_PORTS] = {
	[0 ... MAX_USB2_PORTS-1] = {0, 0, USB_OC_PIN_SKIP, USB_PORT_SKIP}
};
const struct usb3_port_setting mainboard_usb3_ports[MAX_USB3_PORTS] = {
	[0 ... MAX_USB3_PORTS-1] = {0, USB_OC_PIN_SKIP, 0}
};

/* Use CAR, not the limited PEI stack. */
static struct air72_bus before;

static void check_hold(unsigned count)
{
	if (get_current_microcode_rev() != AIR72_UCODE_REV ||
	    !air72_inventory(&before, false) || air72_census() != count ||
	    air72_straps() != AIR72_MICRON_8G)
		die("Air72: microcode, topology or strap change");
}

void mainboard_romstage_entry(void)
{
	const unsigned count = air72_census();
	if (!air72_inventory(&before, true))
		die("Air72: unexpected ECAM identity");
	check_hold(count);
	systemagent_early_init();
	pch_early_init();
	struct chipset_power_state *ps = fill_power_state();
	/* A power-loss indication is required but cannot prove reset provenance. */
	if ((ps->pm1_sts & WAK_STS) || ps->prev_sleep_state != ACPI_S5 ||
	    (ps->gen_pmcon2 & (SYSTEM_RESET_STS | THERMTRIP_STS)) ||
	    ps->gen_pmcon3 == UINT16_MAX || !(ps->gen_pmcon3 & (PWR_FLR | SUS_PWR_FLR)))
		die("Air72: no warm or resume path");
	set_max_freq();
	intel_early_me_status();
	intel_me_hsio_version(&ps->hsio_version, &ps->hsio_checksum);
	check_hold(count);

	/* Full training only. Never use or save a different owner's training cache. */
	struct pei_data pei = {0};
	broadwell_fill_pei_data(&pei);
	if (!air72_memory_config(&pei, air72_straps()))
		die("Air72: unsupported PEI or RAM");
	pei.boot_mode = ps->prev_sleep_state;
	size_t bytes = 0;
	void *code = cbfs_ro_map("mrc.bin", &bytes);
	air72_verify_mrc(code, bytes);
	check_hold(count);
	int status = ((pei_wrapper_entry_t)code)(&pei);
	check_hold(count);
	const uint32_t revision = air72_mrc_revision();
	if (status || !revision || !air72_memory_result(&pei, mchbar_read32(MAD_DIMM(0)),
	    mchbar_read32(MAD_DIMM(1)), mchbar_read32(MC_BIOS_DATA),
	    ((uint64_t)pci_read_config32(HOST_BRIDGE, TOM + 4) << 32) |
	    pci_read_config32(HOST_BRIDGE, TOM)))
		die("Air72: failed memory training");
	if (!air72_low_memory() || cbmem_recovery(false) || !cbmem_online() ||
	    romstage_handoff_init(false))
		die("Air72: CBMEM setup failed");
	struct air72_bus *record = cbmem_add(AIR72_BUS_ID, sizeof(before));
	if (!record)
		die("Air72: no room for PCI inventory");
	*record = before;
	if (!air72_training_sample(revision))
		die("Air72: DRAM pattern test failed");
	check_hold(count);
}
