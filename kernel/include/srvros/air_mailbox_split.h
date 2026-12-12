#ifndef SRVROS_AIR_MAILBOX_SPLIT_H
#define SRVROS_AIR_MAILBOX_SPLIT_H
#include <srvros/vmm.h>

/* Diagnostic CPU0 only. No right to touch mailbox data or the GPU.
 * A retained result forbids further device initialization or frame reuse. */
struct air_split_report {
    uint64_t table, original, restored;
    unsigned step, invalidations, neighbors, absent, returned;
    bool retained;
};
bool air_mailbox_split(struct air_split_report *, uint64_t root, uint64_t table,
                       const struct vmm_alias_ram *, unsigned count,
                       bool (*exercise)(void *), void *context);
#endif
