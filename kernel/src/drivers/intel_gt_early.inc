/* Dedicated Air kernel only. The joint idle diagnostic permits only static
 * AP mailboxes and its private LAPIC tick. No framebuffer console, IRQ-driven
 * worker, USB, storage or network driver may run during this interval.
 * The boot log stays in RAM until the original panel has been returned. */
#include <srvros/display_access.h>
static struct display_access_token early_cpu;
static bool early_started,early_attempted,early_returned;
bool intel_early_clients_ready(void) { return early_returned; }
extern bool intel_early_seed_imported(void);
extern bool intel_early_seed_returned(void);
extern volatile struct limine_firmware_type_request intel_gt_bootstrap_firmware_request;

static bool early_serial(void)
{
#ifdef SRVROS_INTEL_DISPLAY_HOST_TEST
    return test_serial;
#else
    uint64_t flags;
    __asm__ volatile("pushfq; popq %0":"=r"(flags)::"memory");
    return !(flags&512);
#endif
}

#if defined(SRVROS_AIR71_EFI_WAKE) || (defined(SRVROS_INTEL_GT_HANDOFF_ONLY) && !defined(SRVROS_INTEL_GT_WAKE_ONLY))
static const char *early_observer_command;
#endif
static bool early_select(const char *cmdline)
{
    const struct limine_firmware_type_response *fw=intel_gt_bootstrap_firmware_request.response;
    const struct limine_framebuffer_response *r=framebuffer_request.response;
    if (early_started || !early_serial() || !fw || fw->revision ||
        fw->firmware_type!=LIMINE_FIRMWARE_TYPE_EFI64 || !r || r->framebuffer_count!=1 ||
        !r->framebuffers || !r->framebuffers[0] || !r->framebuffers[0]->address ||
        !intel_gt_boot_gt_bootstrap_recipe(cmdline) ||
        !intel_boot_select(INTEL_BOOT_OBSERVER) ||
        !display_access_acquire(0x4541524c59ull,&early_cpu)) return false;
#if defined(SRVROS_AIR71_EFI_WAKE) || (defined(SRVROS_INTEL_GT_HANDOFF_ONLY) && !defined(SRVROS_INTEL_GT_WAKE_ONLY))
    early_observer_command=cmdline;
#endif
    early_started=true;
    return true;
}

#if defined(SRVROS_INTEL_GT_HANDOFF_ONLY) || defined(SRVROS_INTEL_GT_PRESENT)
extern const char *intel_observation_finish(void);
extern bool intel_observation_clean(void);
extern void intel_observation_report(const char *);
static const char *early_stop;

static const char *early_observe(struct limine_framebuffer *fb)
{
    if (!intel_early_seed_imported()) return "efi-seed";
    if (intel_boot_claimed_client()!=INTEL_BOOT_OBSERVER || !intel_display_probe_report()) return "display";
    intel_display_backing_probe_boot(fb);
    if (!intel_display_backing_probe_report()) return "backing";
    intel_cache_probe_boot();
    if (!intel_cache_probe_report()) return "cache";
    return NULL;
}
#endif

#ifdef SRVROS_AIR71_BCS_IDLE
/* Inventory once. A refused timer path may still need early_takeover
 * for cleanup. Never remap ECAM if enumeration already ran. */
static bool early_pci_scanned;
bool air71_prepare_pci(void)
{
    if (!early_started || early_attempted || early_pci_scanned) return false;
    if (!early_serial() || !timer_reference_ready() ||
        !display_access_held(&early_cpu) || !display_present_handoff_idle() ||
        intel_boot_policy()!=INTEL_BOOT_OBSERVER || intel_boot_claimed_client()) return false;
    pci_init();
    early_pci_scanned=true;
    return true;
}
#endif

static bool early_takeover(void)
{
    if (!early_started || early_attempted) return false;
    early_attempted=true;
    if (!early_serial() || !timer_reference_ready() ||
        !display_access_held(&early_cpu) || !display_present_handoff_idle() ||
        intel_boot_policy()!=INTEL_BOOT_OBSERVER || intel_boot_claimed_client()) return false;
    struct limine_framebuffer *fb=framebuffer_request.response->framebuffers[0];
#ifdef SRVROS_AIR71_BCS_IDLE
    if (!early_pci_scanned) pci_init();
#else
    pci_init();
#endif
#if defined(SRVROS_AIR71_EFI_WAKE) || (defined(SRVROS_INTEL_GT_HANDOFF_ONLY) && !defined(SRVROS_INTEL_GT_WAKE_ONLY))
    intel_display_probe_cmdline(fb,early_observer_command);
#else
    intel_display_probe_boot(fb);
#endif
#if defined(SRVROS_INTEL_GT_HANDOFF_ONLY) || defined(SRVROS_INTEL_GT_PRESENT)
    /* Save a refusal only after all transient mappings and display tokens
     * are gone. The presentation profile additionally verifies handback. */
    early_stop=early_observe(fb);
    if (!early_serial() || !intel_observation_clean() ||
        !display_access_release(&early_cpu,true)) return false;
    if (!early_stop) {
        if (!intel_ggtt_window_probe_report()) early_stop="window";
        else if (!intel_handoff_probe_report()) early_stop="handoff";
        else if (!intel_gt_preflight_probe_report()) early_stop="preflight";
        else if (!intel_gt_firmware_probe_report()) early_stop="firmware";
        else {
            if (!early_serial() || !intel_observation_clean() || !display_access_allowed() ||
                !display_present_handoff_idle()) return false;
            early_stop=intel_observation_finish();
            if (!early_stop) return false;
        }
    }
    if (!early_serial() || !intel_observation_clean() || !display_access_allowed() ||
        !display_present_handoff_idle() || intel_gt_wake_retained() ||
        intel_display_hda_owner_retained()) return false;
#if defined(SRVROS_AIR71_EFI_WAKE) && defined(SRVROS_INTEL_GT_RING_CHECK) && !defined(SRVROS_INTEL_DISPLAY_HOST_TEST)
    extern void intel_air71_panel_finish(void);
    intel_air71_panel_finish();
    if (!early_serial() || !intel_observation_clean() || !display_access_allowed() || !display_present_handoff_idle()) return false;
#endif
#else
    if (!intel_early_seed_imported() || intel_boot_claimed_client()!=INTEL_BOOT_OBSERVER ||
        !intel_display_probe_report()) return false;
    intel_display_backing_probe_boot(fb);
    if (!intel_display_backing_probe_report()) return false;
    intel_cache_probe_boot();
    if (!intel_cache_probe_report() || !early_serial() || !display_access_held(&early_cpu) ||
        !display_access_release(&early_cpu,true)) return false;
    /* The short-lived handoff, firmware and GT probes each require their
     * own token. Ordinary display entries remain closed across all gaps. */
    if (!intel_ggtt_window_probe_report() || !intel_handoff_probe_report() ||
        !intel_gt_preflight_probe_report() || !intel_gt_firmware_probe_report() ||
        !early_serial() || !intel_gt_wake_probe_report(INTEL_GT_PARK_DEFAULT) ||
        !early_serial() || intel_gt_wake_retained() || intel_display_hda_owner_retained() ||
        !intel_window_handoff_clean() || !display_access_allowed() ||
        !display_present_handoff_idle() || !intel_early_seed_returned()) return false;
#endif
    early_returned=true;
    return true;
}
