#ifndef SRVROS_MACHINE_PROFILE_H
#define SRVROS_MACHINE_PROFILE_H

#include <stdint.h>

struct limine_memmap_response;
struct limine_smbios_response;

/* Boot identity and candidate hardware only. No resource or driver grants. */
enum machine_id {
    MACHINE_UNKNOWN, MACHINE_AIR61, MACHINE_AIR62, MACHINE_AIR71, MACHINE_AIR72,
    MACHINE_PRO81, MACHINE_PRO112, MACHINE_PRO121, MACHINE_COUNT
};

enum machine_input { MACHINE_XHCI, MACHINE_EHCI };

struct machine_profile {
    enum machine_id id;
    const char *model, *board;
    enum machine_input input;
    unsigned scale;     /* Suggested maximum default at native resolution. */
    uint16_t topcase;   /* Expected Apple product, still requires descriptor checks. */
};

enum machine_status {
    MACHINE_MISSING, MACHINE_MALFORMED, MACHINE_CONFLICT, MACHINE_UNSUPPORTED, MACHINE_MATCHED
};

struct machine_detection {
    enum machine_status status;
    const struct machine_profile *profile; /* Static catalog entry only for MACHINE_MATCHED. */
};

const char *machine_status_name(enum machine_status status);
const char *machine_input_name(enum machine_input input);

/* Inputs must be NUL terminated. No firmware strings are retained. */
struct machine_detection machine_match(const char *system_vendor, const char *model,
                                       const char *board_vendor, const char *board);
struct machine_detection machine_detect(const struct limine_smbios_response *smbios,
                                        const struct limine_memmap_response *map, uint64_t hhdm);

/* Cached during display_profile_init. Does not retain firmware mappings. */
struct machine_detection machine_current(void);

#endif
