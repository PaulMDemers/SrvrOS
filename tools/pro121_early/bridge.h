#pragma once
#if !__STDC_HOSTED__ || defined(NDEBUG)
#error This is an assertion-enabled host simulation only
#endif
#include <srvros/display_access.h>
#include <stddef.h>

/* The two pinned branches compile separately. Only this data crosses
 * between them. The synthetic DMA addresses are never used as GGTT PTEs. */
struct early_pair {
    struct display_access_token token;
    uint64_t physical[2][3];
    void *cpu[6];
    size_t bytes[6];
};
enum boundary { CLAIM, ATTACH, MAP, START, PRESENT, RESTORE, DRAIN, RELEASE };
enum scenario { MOVE, BIND_LOSS, COPY_LOSS, SA_LOSS, TLB_LOSS, RESTORE_LOSS, RELEASE_LOSS,
                PIXEL_LOSS, BUSY_READER, DIRTY_READER, REPLAY_READER, EXIT_READER };
bool early_held(const struct early_pair *);
bool early_checkpoint(const struct early_pair *,enum boundary,unsigned);
bool run_desktop(const struct early_pair *,enum scenario);
bool close_desktop(const struct early_pair *);
bool early_publish(const struct early_pair *,unsigned);
bool early_retired(const struct early_pair *,unsigned,unsigned);

/* An independent handback experiment. Single-image boot never owns B. */
enum handback_case {
    HB_CLEAN, HB_NO_PROVIDER, HB_NO_SSD_ROUTE, HB_NO_DRAIN, HB_MISSING_ACK,
    HB_PARTIAL, HB_BAD_TLB, HB_FORWARD, HB_PIXELS, HB_STALE_SCANOUT, HB_RETURN, HB_READER, HB_UNRESTORED,
    HB_EXPIRED, HB_STALE_BOOT, HB_STALE_TOKEN, HB_STALE_GROUP, HB_STALE_MAPPING,
    HB_CHANGED_IMAGE, HB_CHANGED_RING, HB_QUEUE_DRIFT, HB_MISSING_OWNER,
    HB_SECOND_FAILED, HB_LOST_LEASE, HB_REUSE, HB_RESTORE_LOSS, HB_FINAL_LOSS, HB_COUNT
};
enum checkout_phase { BEFORE_BIND, BOUND, ON_IMAGE, ON_ORIGINAL, UNBOUND, BEFORE_REVOKE, CHECKOUT_PHASES };
bool checkout_storage(enum checkout_phase);
void check_seed_stop(enum handback_case);
bool boot_image_held(const struct early_pair *);
bool boot_round_trip(const struct early_pair *,enum handback_case);
bool boot_return_intact(const struct early_pair *,enum handback_case);
