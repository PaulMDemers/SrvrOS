#ifndef INTEL_BDW_DP_PROVIDER_H
#define INTEL_BDW_DP_PROVIDER_H

#include "intel_bdw_dp.h"
#include <srvros/intel_display_capture.h>

/* Preinstalled 4 KiB supervisor NX mappings at virtual_base + BAR offset.
 * The independent owner checks effective UC, uniqueness, lifetime and CPU0
 * exclusion. Embed first in the grant context when using this resolver. */
struct bdw_dp_window {
    uint64_t root, virtual_base;
    unsigned physical_bits;
    bool link;
};
volatile uint32_t *bdw_dp_resolve_uc(void *, uint64_t physical_page, bool store);

/* One serialized Air7,1 operation under a separate, exclusive grant.
 * The caller owns the mappings and the unpinned CPU exclusion. held()
 * must validate the same UC aliases, powered hardware, protected panel,
 * firmware exclusion, known direct DP route and cable generation on
 * every access. A live HPD level alone cannot detect a replacement sink.
 * Supply resolve_uc OR a pair of ordered BAR0-relative DWORD operations.
 * resolve_uc must check the current CR3 and exact physical page, UC type
 * and permissions of an already pinned mapping, returning its page base
 * or NULL. Discovery needs stores only to the PCH AUX page. A link trial
 * additionally needs the DDI, transcoder B and pipe B pages. No reentry. */
struct bdw_dp_grant {
    struct display_access_token exclusion;
    enum bdw_dp_port port;
    uint64_t epoch;
    unsigned max_lanes, rawclk_mhz;
    void *ctx;
    bool (*held)(void *, enum bdw_dp_port, uint64_t);
    bool (*identity)(void *, struct intel_capture_identity *);
    volatile uint32_t *(*resolve_uc)(void *, uint64_t physical_page, bool store);
    bool (*read)(void *, uint32_t, uint32_t *);
    enum intel_gt_write (*write)(void *, uint32_t, uint32_t);
    uint64_t (*now)(void *);
    void (*delay)(void *, unsigned);
};

enum bdw_aux_fault {
    BDW_AUX_OK, BDW_AUX_INPUT, BDW_AUX_GRANT, BDW_AUX_PROFILE, BDW_AUX_CLOCK,
    BDW_AUX_HPD, BDW_AUX_POWER, BDW_AUX_ROUTE, BDW_AUX_BUSY, BDW_AUX_IO,
    BDW_AUX_PROTOCOL, BDW_AUX_TIMEOUT, BDW_AUX_REPLY, BDW_AUX_CLEAR
};
struct bdw_dp_probe {
    enum bdw_aux_fault fault;
    enum bdw_dp_error error;
    uint32_t status;
    unsigned transactions, writes, source_writes, recovery, equalization;
    bool activated, restored;
    bool retained;
    struct bdw_dp_sink sink;
    struct bdw_dp_plan plan;
};

/* No session or register access escapes. On retained, leave the grant,
 * CPU exclusion pin, power and mappings intact until reset. */
bool bdw_dp_probe_external(struct bdw_dp_probe *, const struct intel_capture_result *,
                           const struct bdw_dp_grant *);

/* A separate, already staged and dark pipe B. reserved() checks exclusive
 * pipe, clocks, watermarks, panel and complete scanout backing (including
 * fetch padding) throughout. phy is the qualified, preloaded DP table. */
struct bdw_dp_route {
    uint32_t surface, stride, watermark, panel_surface;
    uint32_t phy[9][2];
    bool (*reserved)(void *, const struct bdw_dp_route *);
};

/* Activate once, check frame progress, then restore the dark source.
 * Only true proves both activation and retirement. Retention as above. */
bool bdw_dp_trial_external(struct bdw_dp_probe *, const struct intel_capture_result *,
                           const struct bdw_dp_grant *, const struct bdw_dp_route *);

#endif
