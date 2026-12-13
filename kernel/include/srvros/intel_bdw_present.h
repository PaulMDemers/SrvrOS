#ifndef SRVROS_INTEL_BDW_PRESENT_H
#define SRVROS_INTEL_BDW_PRESENT_H

#include <srvros/intel_bdw_primary_flip.h>
#include <srvros/scanout_lifetime.h>
#include <srvros/scanout_memory.h>

struct intel_bdw_present;
struct intel_bdw_present_io {
    struct bdw_flip_io flip;
    bool (*held)(void *,const struct intel_bdw_present *);
    /* A confirmed latch is necessary. The provider separately checks that
     * every old-surface reader and its prefetch have finished. The receipt
     * is borrowed for this call and may be reused after completion. */
    bool (*old_reader_retired)(void *,const struct intel_bdw_primary_flip *);
};
struct intel_bdw_present_config {
    /* The from fields identify inherited scanout. Each request supplies the
     * actual endpoints, serial and admission clock before it enters the core. */
    struct bdw_flip_binding route;
    struct scanout_profile profile;
    struct scanout_memory_token buffers[2];
    uint64_t sequence_floor;
};
struct intel_bdw_present {
    const struct intel_bdw_present *object;
    struct intel_bdw_present_config config;
    struct intel_bdw_present_io io;
    struct scanout_lifetime lifetime;
    struct scanout_reader readers[2];
    struct scanout_token pending;
    struct bdw_flip_source source;
    struct intel_bdw_primary_flip flip;
    unsigned retirement_polls;
    bool busy;
};

/* The device owner provides two distinct published buffers and keeps their
 * allocations, translations, and the original display/backing in place until
 * RETIRED. Faulted controllers and their storage stay owned by the provider. */
bool intel_bdw_present_open(struct intel_bdw_present *,struct scanout_pool *,uint64_t owner,
    const struct intel_bdw_present_config *,struct intel_bdw_present_io);
bool intel_bdw_present_copy(struct intel_bdw_present *,
    bool (*write_and_publish)(void *,uint64_t,uint64_t),void *);
bool intel_bdw_present_submit(struct intel_bdw_present *);
enum bdw_flip_status intel_bdw_present_poll(struct intel_bdw_present *);
/* Stops new copies. Finish a pending request, then submit/poll the restore
 * to inherited scanout. The owner retires mappings after SCANOUT_RETIRED. */
bool intel_bdw_present_close(struct intel_bdw_present *);

#endif
