#ifndef SRVROS_MACHINE_SMBIOS_H
#define SRVROS_MACHINE_SMBIOS_H

#include <srvros/machine_profile.h>
#include <stdbool.h>

/* Private compatibility results. Old display and radio code checks the
 * first Type 1/2 records and has its own rules for combining tables.
 * Never use these hints as a unified boot decision. */
struct machine_hints {
    enum machine_id model, pair;
};

enum machine_id machine_model_hint(const char *vendor, const char *model);
struct machine_detection machine_identify(const struct limine_smbios_response *smbios,
    const struct limine_memmap_response *map, uint64_t hhdm, struct machine_hints hints[2]);

#endif
