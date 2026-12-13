#ifndef SRVROS_INTEL_BDW_RCS_SEED_H
#define SRVROS_INTEL_BDW_RCS_SEED_H

#include <stdbool.h>
#include <stdint.h>
#include <srvros/scanout_space.h>

/* Pre-existing linear translations on Air7,2. Pages 2 and 3 are holes.
 * All staging buffers are ordinary private CPU RAM, never aperture aliases. */
enum { BDW_SEED_FIRST=12352, BDW_SEED_SPAN=26, BDW_SEED_USED=24,
       BDW_SEED_SAVE=5, BDW_SEED_MARKER=512, BDW_SEED_WORDS=1024 };
#define BDW_SEED_PHYSICAL 0x8f041000ull
struct bdw_rcs_seed {
    uint64_t pdp0, marker;
    uint32_t context_id;
};
struct bdw_seed_image {
    uint32_t page[BDW_SEED_SPAN][BDW_SEED_WORDS];
};
static inline bool bdw_seed_used(unsigned i)
{
    return i<BDW_SEED_SPAN && i!=2 && i!=3;
}
bool intel_bdw_seed_build(const struct bdw_rcs_seed *,struct bdw_seed_image *,uint64_t *);
bool intel_bdw_seed_verify(const struct bdw_rcs_seed *,const struct bdw_seed_image *,uint64_t);
/* Only meaningful after a single witnessed submission, context retirement
 * and synchronization of the readback buffer. No GGTT write authority. */
bool intel_bdw_seed_observed(const struct bdw_rcs_seed *,const struct bdw_seed_image *,
                             uint64_t,const uint32_t restored[8]);

/* One original CPU0 provider per boot. Its grant must cover this exact
 * span from before any possible dirty GT use, or independently establish
 * that stale lines cannot write into it. Never use the requested flush to
 * grant access to its own storage. The provider owns firmware exclusion,
 * BAR/peer retirement, the display pin, directory RAM and all submission
 * ports. All callbacks are synchronous and bounded by the same deadline. */
/* The high half distinguishes a torn completion from a fresh post-sync. */
static inline uint64_t bdw_seed_marker(uint64_t epoch,uint64_t serial)
{
    if (!epoch || !serial || epoch>UINT32_MAX || serial>UINT32_MAX) return 0;
    return epoch<<32 | serial;
}
struct bdw_seed_trial;
struct bdw_seed_source {
    const struct bdw_seed_source *self;
    const struct bdw_seed_trial *consumer;
    void *owner;
    const struct scanout_interval *loan;
    uint64_t parent_serial, root, epoch, serial, deadline, generation;
    struct bdw_rcs_seed config;
};
struct bdw_seed_event {
    uint64_t descriptor, serial, epoch;
    uint64_t started, completed, retired;
    uint32_t hwsp, restored[8];
};
struct bdw_seed_io {
    bool (*held)(const struct bdw_seed_source *);
    /* Return the original independently established generation for the
     * physical page or zero. Missing evidence denies even the backup. */
    uint64_t (*exclusive)(const struct bdw_seed_source *,uint64_t physical);
    uint64_t (*now)(void *);
    bool (*pte)(void *,uint32_t index,uint64_t *);
    bool (*read)(void *,uint32_t index,uint32_t *page);
    bool (*write)(void *,uint32_t index,const uint32_t *page);
    bool (*sync)(void *);
    bool (*bank)(void *,unsigned,uint32_t *);
    /* Submit once, witness matching context-status transitions and wait
     * for retirement. Return only after synchronizing the result pages. */
    bool (*run)(const struct bdw_seed_source *,uint64_t descriptor,uint32_t hwsp,
                struct bdw_seed_event *);
};
struct bdw_seed_trial {
    const struct bdw_seed_trial *self;
    const struct bdw_seed_source *source;
    struct bdw_seed_image image, backup, readback;
    struct bdw_seed_event event;
    uint64_t descriptor,last;
    unsigned installs, restores;
    bool retained, issued, restored;
};
bool intel_bdw_seed_reserved(const struct scanout_interval *,const void *driver,
                             uint64_t serial,uint64_t parent_serial);
bool intel_bdw_seed_execute(struct bdw_seed_trial *,struct bdw_seed_source *,struct bdw_seed_io);
#endif
