#ifndef SRVROS_AIR72_EVENTS_H
#define SRVROS_AIR72_EVENTS_H

#include <stdbool.h>
#include <stdint.h>
#include <srvros/arch.h>

/* Air7,2 only. Caller has checked the firmware, root, clock and wake page,
 * quiesced logging and masked interrupts. Never used by ordinary Home. */
/* Visit the final armed interval once. The read-only guard expires when
 * visit returns. Only the dedicated S3 profile may commit sleep here. */
struct air72_sources;
/* Only the controller profile supplies this capability. Its owner must
 * keep interrupts masked if a modified device cannot be handed back. */
struct air72_controller {
    bool (*decoded)(void);
    bool unsafe, resumed, desktop, retained;
};
struct air72_checkpoint {
    bool (*visit)(void *context, const struct air72_sources *sources);
    void *context;
    struct air72_controller *controller;
};
bool air72_event_tables(void);
/* Firmware return only, after vector withdrawal. */
#include "air72_wake.h"
/* Zero means the PCI comparison may proceed. */
enum air72_cleanup air72_wake_restore(const struct air72_sources *sources);
/* Seed only from validated ranges. The interpreter never maps the source. */
struct air72_aml_seed {
    const volatile uint8_t *gnvs, *pnvs, *clid;
    uint32_t smbus;
    uint8_t pad28, pad46;
};
bool air72_snapshot_policy(void *rsdp, struct limine_memmap_response *map,
                           const struct air72_aml_seed *seed);
bool air72_resume_sources(const struct air72_sources *sources);
bool air72_sources_ready(const struct air72_sources *sources);
bool air72_event_checkpoint(const volatile uint8_t *facs, const struct air72_checkpoint *checkpoint);
bool air72_event_check(const volatile uint8_t *facs, enum air72_s3_check check);

#endif
