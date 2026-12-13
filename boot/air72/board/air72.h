/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef AIR72_BOARD_H
#define AIR72_BOARD_H

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

#define AIR72_UCODE_REV 0x2fu
#define AIR72_MICRON_8G 5u
#define AIR72_STRAP_ERROR 16u

#define AIR72_BUS_ID 0x41373249u
struct air72_bus {
	uint32_t id[256];
};
uint32_t air72_mrc_revision(void);
bool air72_training_sample(uint32_t revision);
bool air72_low_memory(void);
bool air72_inventory(struct air72_bus *bus, bool capture);
unsigned int air72_census(void);
unsigned int air72_straps(void);
void air72_verify_mrc(const void *code, size_t bytes);
#endif
