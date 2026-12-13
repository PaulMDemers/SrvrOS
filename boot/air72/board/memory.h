/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef AIR72_MEMORY_H
#define AIR72_MEMORY_H

#include <soc/pei_data.h>
#include <string.h>
#include <smbios.h>
#include "air72.h"

_Static_assert(PEI_VERSION == 22 && sizeof(void *) == 4, "Broadwell PEI v22, IA32 only");

/* J113 051-00385 sheets 7, 20-23, 63. CPU byte -> package byte.
 * Channel B swaps 6/7 too. CAA/CLK0 drives the lower four bytes,
 * CAB/CLK1 the upper four. Both packages share rank selects. */
static const uint8_t air72_dqs[2][8] = {
	{1, 0, 3, 2, 5, 4, 6, 7},
	{1, 0, 3, 2, 5, 4, 7, 6},
};
static const uint8_t air72_pi[6][2] = {
	{0x0f, 0xf0}, {0, 0xf0}, {0x0f, 0xf0}, {0x0f, 0}, {0xff, 0}, {0xff, 0}
};
static const uint8_t air72_spd[256] = {
#include "micron.inc"
};

static bool air72_memory_config(struct pei_data *p, unsigned straps)
{
	if (straps != AIR72_MICRON_8G || p->pei_version != PEI_VERSION || p->board_type != BOARD_TYPE_ULT ||
	    p->boot_mode || p->saved_data || p->saved_data_size || p->usbdebug ||
	    p->dq_pins_interleaved)
		return false;
	p->dimm_channel0_disabled = p->dimm_channel1_disabled = 2;
	p->max_ddr3_freq = 1600;
	p->disable_saved_data = 1;
	for (unsigned ch = 0; ch < 2; ++ch) {
		if (p->spd_addresses[2*ch] || p->spd_addresses[2*ch+1])
			return false;
		memcpy(p->spd_data[ch][0], air72_spd, sizeof(air72_spd));
		memcpy(p->dq_map[ch], air72_pi, sizeof(air72_pi));
		memcpy(p->dqs_map[ch], air72_dqs[ch], sizeof(air72_dqs[ch]));
	}
	return true;
}

/* No CBMEM allocation or DRAM write by the board until both the MRC
 * report and the two independent controller decoders agree. */
static bool air72_memory_result(const struct pei_data *p, uint32_t mad0,
				uint32_t mad1, uint32_t ratio, uint64_t tom)
{
	if (p->meminfo.dimm_cnt != 2 || (tom & ~1ull) != (8ull << 30) ||
	    ratio != 6 || (mad0 & 0x031fffff) != 0x20010 ||
	    (mad1 & 0x031fffff) != 0x20010)
		return false;
	unsigned channels = 0;
	for (unsigned i = 0; i < 2; ++i) {
		const struct pei_dimm_info *d = &p->meminfo.dimm[i];
		if (d->channel_num > 1 || d->dimm_num || d->dimm_size != 4096 ||
		    d->rank_per_dimm != 2 || d->ddr_frequency != 1600 ||
		    d->ddr_type != MEMORY_TYPE_LPDDR3 || d->bus_width != 3 ||
		    d->mod_id != 0x2c80 ||
		    memcmp(d->module_part_number, air72_spd + 128, 18))
			return false;
		channels |= 1u << d->channel_num;
	}
	return channels == 3;
}
#endif
