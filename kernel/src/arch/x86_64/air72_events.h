#ifndef SRVROS_AIR72_EVENTS_H
#define SRVROS_AIR72_EVENTS_H

#include <stdbool.h>
#include <stdint.h>
#include <srvros/arch.h>

/* Air7,2 only. Caller has checked the firmware, root, clock and wake page,
 * quiesced logging and masked interrupts. Never used by ordinary Home. */
/* Visit the final armed interval once. The read-only guard expires when
 * visit returns. No EC command or PM write is allowed in the visitor. */
struct air72_sources;
struct air72_checkpoint {
    bool (*visit)(void *context, const struct air72_sources *sources);
    void *context;
};
bool air72_event_tables(void);
/* Seed only from validated ranges. The interpreter never maps the source. */
struct air72_aml_seed {
    const volatile uint8_t *gnvs, *pnvs, *clid;
    uint32_t smbus;
    uint8_t pad28, pad46;
};
bool air72_snapshot_policy(void *rsdp, struct limine_memmap_response *map,
                           const struct air72_aml_seed *seed);
bool air72_sources_ready(const struct air72_sources *sources);
bool air72_event_checkpoint(const volatile uint8_t *facs, const struct air72_checkpoint *checkpoint);
bool air72_event_check(const volatile uint8_t *facs, enum air72_s3_check check);

#endif
