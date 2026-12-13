/* SPDX-License-Identifier: GPL-2.0-only */
#include <bootblock_common.h>
#include <console/console.h>
#include <cpu/intel/microcode.h>
#include "air72.h"

void bootblock_mainboard_early_init(void)
{
	air72_census();
	if (get_current_microcode_rev() != AIR72_UCODE_REV)
		die("Air72: unsupported BSP microcode");
	if (air72_straps() != AIR72_MICRON_8G)
		die("Air72: unsupported memory straps");
	air72_census();
}
