#ifndef SRVROS_INTEL_GT_BOOT_H
#define SRVROS_INTEL_GT_BOOT_H
#include <srvros/intel_gt_access.h>
/* Explicit cooperative EFI policy, not a proof that opaque SMM is absent.
 * Trusted firmware must yield boot-time requester control after EFI handoff.
 * Grants cover a bounded wake lease only, never engine or memory ownership. */
struct intel_gt_boot_facts {
 bool compiled,recipe,loader,efi64,profile,serialized,excluded,prerequisites,firmware_quiet,requesters_quiet;
};
#define INTEL_GT_BOOT_FACTS 10u
bool intel_gt_boot_completion_recipe(const char *);
bool intel_gt_boot_bcs_reset_recipe(const char *);
bool intel_gt_boot_reset_ready_recipe(const char *);
bool intel_gt_boot_reader_recipe(const char *);
bool intel_gt_boot_hda_lease_recipe(const char *);
bool intel_gt_boot_hda_owner_recipe(const char *);
bool intel_gt_boot_hda_recipe(const char *);
bool intel_gt_boot_blitter_recipe(const char *);
bool intel_gt_boot_engine_recipe(const char *);
bool intel_gt_boot_recipe(const char *);
uint32_t intel_gt_boot_grants(const struct intel_gt_boot_facts *);
enum intel_gt_park_mode {
    INTEL_GT_PARK_DEFAULT,
    INTEL_GT_PARK_UPPER,
    INTEL_GT_PARK_DRAIN,
};
bool intel_gt_wake_probe_report(enum intel_gt_park_mode park_mode);
/* Sticky terminal diagnostic state; automatic return must not reset past it. */
bool intel_gt_wake_retained(void);
bool intel_gt_boot_hda_shutdown_recipe(const char *);
bool intel_gt_boot_shutdown_recipe(const char *);
bool intel_gt_boot_bcs_shutdown_recipe(const char *);
bool intel_gt_boot_engine_prepare_recipe(const char *);
bool intel_gt_boot_held_reset_recipe(const char *);
bool intel_gt_boot_held_interval_recipe(const char *);
bool intel_gt_boot_rehold_recipe(const char *);
bool intel_gt_boot_joint_recipe(const char *);
bool intel_gt_boot_held_requester_recipe(const char *);
bool intel_gt_boot_requester_recipe(const char *);
bool intel_gt_boot_takeover_recipe(const char *);
bool intel_gt_boot_gpu_hold_recipe(const char *);
bool intel_gt_boot_ring_transition_recipe(const char *);
bool intel_gt_boot_joint_admit_recipe(const char *);
bool intel_gt_boot_ring_entry_recipe(const char *);
bool intel_gt_boot_ring_reset_recipe(const char *);
bool intel_gt_boot_entry_requester_recipe(const char *);
bool intel_gt_boot_nonzero_source_recipe(const char *);
bool intel_gt_boot_startup_source_recipe(const char *);
bool intel_gt_boot_source_engines_recipe(const char *);
bool intel_gt_boot_source_audit_recipe(const char *);
bool intel_gt_boot_vtd_drain_recipe(const char *);
bool intel_gt_boot_source_requester_recipe(const char *);
bool intel_gt_boot_startup_transfer_recipe(const char *);
bool intel_gt_boot_startup_buffers_recipe(const char *);
bool intel_gt_boot_nonzero_reset_recipe(const char *);
bool intel_gt_boot_gt_bootstrap_recipe(const char *);
#ifdef SRVROS_AIR_DESKTOP
bool intel_gt_boot_ordinary_home(const char *);
#endif
#endif
