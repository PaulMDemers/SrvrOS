#ifndef SRVROS_AIR_MAILBOX_SPLIT_H
#define SRVROS_AIR_MAILBOX_SPLIT_H
#include <srvros/vmm.h>

/* Diagnostic CPU0 only. No right to touch mailbox data or the GPU.
 * A retained result forbids further device initialization or frame reuse. */
#define AIR_SPLIT_BACKING 0xffffc001f5100000ull
#define AIR_SPLIT_EDP 0xffffc001f5180000ull
#define AIR_SPLIT_PEER 0xffffc001f5300000ull
struct air_split_report {
    uint64_t table, original, restored;
    unsigned step, invalidations, neighbors, absent, returned;
    bool retained;
};
bool air_mailbox_split(struct air_split_report *, uint64_t root, uint64_t table,
                       const struct vmm_alias_ram *, unsigned count, bool drain,
                       bool (*exercise)(void *), void *context);
#endif
