/* SPDX-License-Identifier: GPL-2.0-only */
#include <cbmem.h>
#include <device/pci_ops.h>
#include <soc/pci_devs.h>
#include <soc/systemagent.h>
#include "air72.h"

#define AIR72_SAMPLE_ID 0x41373254u
#define SAMPLE_WORDS 4096u

uint32_t air72_mrc_revision(void)
{
	if (pci_read_config32(HOST_BRIDGE, MCHBAR) != (CONFIG_FIXED_MCHBAR_MMIO_BASE | 1) ||
	    pci_read_config32(HOST_BRIDGE, MCHBAR + 4))
		return 0;
	uint32_t rev = mchbar_read32(MRC_REVISION);
	return rev == UINT32_MAX ? 0 : rev;
}

/* Address-sensitive data and its complement expose a stuck bit or an alias
 * within this allocation. Read again after CAR teardown. No arbitrary RAM,
 * display memory or previously allocated CBMEM entry is used as scratch. */
static uint32_t pattern(unsigned index, uint32_t seed)
{
	return (index + 1) * 0x9e3779b9u ^ seed;
}

static bool matches(const volatile uint32_t *data, uint32_t seed)
{
	for (unsigned i = 0; i < SAMPLE_WORDS; ++i)
		if (data[i] != pattern(i, seed))
			return false;
	return true;
}

bool air72_training_sample(uint32_t revision)
{
	const size_t bytes = SAMPLE_WORDS * sizeof(uint32_t);
	if (!revision || air72_mrc_revision() != revision)
		return false;
	const struct cbmem_entry *entry = cbmem_entry_find(AIR72_SAMPLE_ID);
#if ENV_SEPARATE_ROMSTAGE
	if (entry)
		return false;
	entry = cbmem_entry_add(AIR72_SAMPLE_ID, bytes);
#endif
	if (!entry || cbmem_entry_size(entry) != bytes)
		return false;
	volatile uint32_t *data = cbmem_entry_start(entry);
	const uintptr_t addr = (uintptr_t)data;
	if (addr < cbmem_top() - (1u << 20) || addr > cbmem_top() - bytes || (addr & 3))
		return false;
#if ENV_SEPARATE_ROMSTAGE
	for (unsigned pass = 0; pass < 2; ++pass) {
		const uint32_t seed = pass ? ~revision : revision;
		for (unsigned i = 0; i < SAMPLE_WORDS; ++i)
			asm volatile ("movnti %1, %0" : "=m"(data[i]) : "r"(pattern(i, seed)));
		asm volatile ("mfence" ::: "memory");
		if (!matches(data, seed))
			return false;
	}
#endif
	return matches(data, ~revision) && air72_mrc_revision() == revision;
}
