#ifndef SRVROS_INTEL_BDW_EXISTING_FLIP_H
#define SRVROS_INTEL_BDW_EXISTING_FLIP_H

#include <srvros/intel_bdw_flip_trial.h>
#include <srvros/scanout_transfer.h>

#define BDW_EXISTING_SLOT 12352u
#define BDW_EXISTING_PAGES 1536u
#define BDW_EXISTING_BYTES (BDW_EXISTING_PAGES * 4096u)
#define BDW_EXISTING_PHYSICAL 0x8f041000ull
#define BDW_EXISTING_COLOR 0x00306090u

enum bdw_existing_flip_stage {
    BDW_EXISTING_EMPTY, BDW_EXISTING_VALIDATE, BDW_EXISTING_PAINT,
    BDW_EXISTING_FLIP, BDW_EXISTING_DRAIN, BDW_EXISTING_RESTORE, BDW_EXISTING_DONE,
};

struct bdw_existing_flip_io {
    void *ctx;
    bool (*read_pte)(void *, uint32_t index, uint64_t *value);
    /* Supply the exclusive CPU alias of this exact span using the live
     * transfer and an admitted CPU cache policy. NULL leaves no alias. */
    volatile uint32_t *(*map)(void *, uint64_t aperture, uint64_t physical, uint32_t bytes);
    bool (*unmap)(void *, volatile uint32_t *, uint32_t bytes);
    /* Complete CPU writes and display-side visibility for the exact span. */
    bool (*visible)(void *, bool restoring);
    /* Prove the original is active and no device access to the candidate
     * remains before the first CPU mapping and again before restoration. */
    bool (*readers_retired)(void *);
};

struct bdw_existing_flip {
    struct bdw_flip_trial flip;
    struct scanout_space_token range;
    volatile uint32_t *alias;
    enum bdw_existing_flip_stage stage;
    bool painted, restored, retained;
};

/* Run against the original active transfer for this entire span. The provider
 * keeps the transfer, original framebuffer and moving parts pinned throughout.
 * Supply separate private storage of BDW_EXISTING_BYTES for the backup. Keep
 * it, the report and provider alive on a retained failure. Forward admission
 * must bind &report->range as its alternate mapping. No GGTT writes. */
bool intel_bdw_existing_flip_run(struct bdw_existing_flip *, struct scanout_transfer *,
    const struct scanout_transfer_token *, const struct bdw_existing_flip_io *,
    const struct bdw_flip_trial_io *, uint32_t expected_crc, uint32_t *backup, uint32_t bytes);

#endif
