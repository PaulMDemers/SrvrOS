#ifndef SRVROS_INTEL_BDW_DISPLAY_TAKEOVER_H
#define SRVROS_INTEL_BDW_DISPLAY_TAKEOVER_H

#include <srvros/intel_bdw_boot_scanout.h>
#include <srvros/intel_bdw_edp_source.h>
#include <srvros/intel_bdw_flr.h>

struct bdw_display_takeover_grant {
    struct bdw_boot_page_binding binding;
    uint64_t scratch;
    uint64_t private_backing, private_marker[2];
};

struct bdw_display_takeover_reset {
    struct bdw_flr_io io;
    struct bdw_flr_pci_image pci;
    struct bdw_flr_drain *drain;
};

struct bdw_display_takeover_io {
    struct bdw_edp_source_io display;
    struct bdw_boot_page_io page;
    /* Prepare the existing reset provider. Read-only, including refusal. */
    bool (*prepare_reset)(void *, const struct bdw_edp_source_image *, const struct bdw_flr_report *,
                          struct bdw_display_takeover_reset *);
    /* Register before blanking. The reset uses this with its own I/O context. */
    bdw_flr_peer_completion_fn peer_writes_retired;
    /* Reestablish clock, well, PPS and PWM under the original dark owner. */
    bool (*recover)(void *, const struct bdw_edp_source_image *, const struct bdw_flr_report *);
    /* Grant one exclusive candidate while dark, for this exact completed reset,
     * under its owner and CPU root and in a newer epoch. The takeover registers
     * the address and calls page.read_pte while dark to verify exact vacancy
     * or the known first-frame alias. A populated grant also requires a fresh
     * permanent relinquishment proof after restoring the original display.
     * Keep both frames, the PTE alias and original backing pinned through
     * return or machine recovery. Keep published scratch pinned for the boot.
     * The probe uses the binding only and needs no replacement frames. */
    bool (*range)(void *, const struct bdw_edp_source_image *, const struct bdw_flr_report *,
                  struct bdw_display_takeover_grant *);
    /* Read the live GGTT size for an above-aperture probe while the same
     * reset owner is active. Return bytes, or zero if it cannot be verified. */
    uint64_t (*ggtt_bytes)(void *, const struct bdw_edp_source_image *, const struct bdw_flr_report *);
    /* Read-only check of live prior-access retirement and exclusive requester,
     * firmware and display-proxy scope for this exact reset and loan. The
     * original framebuffer and fetch tail stay pinned. Both entries require
     * this check around panel recovery. The writer also checks it after the
     * scratch seed and before returning the rolled-back range. */
    bool (*observe_scope)(void *, const struct bdw_edp_source_image *, const struct bdw_flr_report *,
                          const struct bdw_boot_page_source *, const struct scanout_interval *,
                          bool restored);
};

enum bdw_display_takeover_state {
    BDW_TAKEOVER_NEW, BDW_TAKEOVER_RUNNING, BDW_TAKEOVER_REFUSED,
    BDW_TAKEOVER_READY, BDW_TAKEOVER_RETAINED, BDW_TAKEOVER_PROBED,
};

struct bdw_display_takeover_sample {
    uint64_t begin, end, pte;
    bool scoped, read, complete;
};

struct bdw_display_takeover {
    const struct bdw_display_takeover *object;
    struct bdw_edp_cycle_report cycle;
    struct bdw_flr_report reset;
    struct scanout_interval driver_range, recovery_loan;
    struct bdw_boot_page_source seed_source, private_source;
    struct bdw_boot_page seed, page;
    struct bdw_display_takeover_sample probe[2];
    enum bdw_display_takeover_state state;
};

/* One use, with zero-initialized storage outside the stack. Keep the caller's
 * original display lease throughout. A retained result keeps an extra pin.
 * A ready result leaves the verified driver scratch mapping resident. */
bool intel_bdw_display_takeover(struct bdw_display_takeover *, const struct display_access_token *,
                                const struct bdw_display_takeover_io *,
                                const struct bdw_edp_source_image *, const struct bdw_edp_baseline_report *);

/* Exercise the same reset, range loan and panel recovery. Verify the exact
 * baseline PTE while dark and after reset-specific display recovery. An
 * above-aperture probe also checks the live GGTT size. A successful probe
 * returns its range loan and display pin without publishing scratch. */
bool intel_bdw_display_takeover_probe(struct bdw_display_takeover *, const struct display_access_token *,
                                      const struct bdw_display_takeover_io *,
                                      const struct bdw_edp_source_image *, const struct bdw_edp_baseline_report *);

#endif
