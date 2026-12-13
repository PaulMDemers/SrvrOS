/* SPDX-License-Identifier: GPL-2.0-only */
#include <arch/io.h>
#include <device/pci_ops.h>
#include <soc/iomap.h>
#include <soc/pci_devs.h>
#include <soc/lpc.h>
#include <southbridge/intel/common/lpc_def.h>
#include <southbridge/intel/lynxpoint/lp_gpio.h>
#include "air72.h"

/* J113 sheets 2, 15 and 18. External resistors encode RAMCFG[3:0].
 * Never write whole GPIO owner/route/interrupt banks for this probe. */
unsigned int air72_straps(void)
{
	static const uint8_t pins[] = {8, 9, 10, 14};
	const uint32_t input = GPIO_MODE_GPIO | GPIO_DIR_INPUT;
	const uint32_t mode_mask = input | GPIO_INVERT;
	const uint32_t sense_mask = GPIO_PULL_DOWN | GPIO_PULL_UP | GPIO_SENSE_DISABLE;
	unsigned int result = 0;

	if (pci_read_config32(PCH_DEV_LPC, GPIOBASE) != (GPIO_BASE_ADDRESS | 1) ||
	    !(pci_read_config8(PCH_DEV_LPC, GPIO_CNTL) & GPIO_EN))
		return AIR72_STRAP_ERROR;

	for (unsigned int i = 0; i < 4; ++i) {
		const uint16_t port = GPIO_BASE_ADDRESS + GPIO_CONFIG0(pins[i]);
		const uint32_t conf = inl(port);
		const uint32_t sense = inl(port + 4);
		if (conf == UINT32_MAX || sense == UINT32_MAX)
			return AIR72_STRAP_ERROR;
		/* Leave unrelated bits alone. Select input before enabling sensing. */
		if ((conf & mode_mask) != input)
			outl((conf & ~(mode_mask | GPI_LEVEL)) | input, port);
		if (sense & sense_mask)
			outl(sense & ~sense_mask, port + 4);
		const uint32_t first = inl(port);
		if ((first & mode_mask) != input || (inl(port + 4) & sense_mask) ||
		    first != inl(port))
			return AIR72_STRAP_ERROR;
		result |= !!(first & GPI_LEVEL) << i;
	}
	return result;
}
