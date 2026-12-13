#ifndef SRVROS_INTEL_BDW_EXISTING_FLIP_H
#define SRVROS_INTEL_BDW_EXISTING_FLIP_H

#include <srvros/intel_bdw_flip_trial.h>
#include <srvros/intel_bdw_boot_drain.h>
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

/* Only whole X tile rows may be touched via the detiling aperture.
 * The final 128 PTEs are needed by display, not part of the CPU alias. */
#define BDW_FENCED_IMAGE_BYTES (6144u * 904u)

/* The original boot owner holds the entire fence. This is never an
 * allocator lease. The provider must continuously exclude firmware,
 * peer writes, engines, proxies and competing aliases for both vectors,
 * including the exact fence configuration. Completion is checked by
 * the embedded drain before the first alias can be opened. Return
 * a nonzero, never reused generation while that ownership remains live.
 * Plane/CRC callbacks must enforce the same lifetime on every access.
 * The CPU alias presents only 904 rows of 6144 bytes. */
struct bdw_fenced_flip_io {
    struct bdw_existing_flip_io pixels;
    bool (*read_register)(void *, uint32_t offset, uint32_t *value);
    uint64_t (*generation)(void *, const struct display_access_token *);
    /* A live provider, never a previously completed drain. The requester
     * generations and peer root must remain queryable after GPU reopening. */
    struct bdw_boot_page_binding binding;
    struct bdw_boot_peer_handoff peer;
    struct bdw_boot_drain_io traffic;
};

struct bdw_fenced_flip {
    struct bdw_flip_trial flip;
    struct bdw_boot_drain drain;
    struct display_access_token display;
    uint64_t generation, boot_gate;
    volatile uint32_t *alias;
    enum bdw_existing_flip_stage stage;
    bool painted, restored, retained;
};

/* The writer owns the boot gate before the drain starts. A separate
 * observation cannot be promoted into a writer. */
bool intel_bdw_fenced_flip_drain(struct bdw_fenced_flip *, const struct bdw_fenced_flip_io *);
bool intel_bdw_fenced_flip_drained(const struct bdw_fenced_flip *);

/* CPU0 serialized. Forward to_mapping must be the report address.
 * Supply exclusive backup storage and a zeroed, stable report. Keep
 * both and the provider pinned on retained failure. */
bool intel_bdw_fenced_flip_run(struct bdw_fenced_flip *, const struct display_access_token *,
    const struct bdw_fenced_flip_io *, const struct bdw_flip_trial_io *,
    uint32_t expected_crc, uint32_t *backup, uint32_t bytes);

#endif
