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
enum scenario { MOVE, BIND_LOSS, COPY_LOSS, RESTORE_LOSS, RELEASE_LOSS };
bool early_held(const struct early_pair *);
bool early_checkpoint(const struct early_pair *,enum boundary,unsigned);
bool run_desktop(const struct early_pair *,enum scenario);
bool close_desktop(const struct early_pair *);
