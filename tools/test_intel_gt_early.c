#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <limine.h>
#include <srvros/intel_boot_claim.h>
#include <srvros/intel_gt_boot.h>
#include <srvros/display_access.h>

volatile struct limine_firmware_type_request intel_gt_bootstrap_firmware_request;
static volatile struct limine_framebuffer_request framebuffer_request;
static struct limine_framebuffer panel;
static struct pci_device gpu={.device=2,.device_id=0x1626,.vendor_id=0x8086,.class_code=3};
static bool test_serial=true;
static int calls,fault;
static bool step(int expected)
{
    assert(!display_access_enter());
    assert(++calls==expected);
    return calls!=fault;
}
static bool timer_reference_ready(void) { return step(1); }
#ifdef SRVROS_INTEL_GT_HANDOFF_ONLY
static bool display_present_handoff_idle(void) { return calls==1 ? step(2) : fault!=14; }
#else
static bool display_present_handoff_idle(void) { return step(calls==1?2:15); }
#endif
void pci_init(void) { assert(calls==2 && !display_access_allowed()); }
static void intel_display_probe_boot(struct limine_framebuffer *fb)
{
    assert(fb==&panel && calls==2);
    assert(intel_boot_claim(INTEL_BOOT_OBSERVER,&gpu));
}
#if defined(SRVROS_INTEL_GT_HANDOFF_ONLY) && !defined(SRVROS_INTEL_GT_WAKE_ONLY)
static void intel_display_probe_cmdline(struct limine_framebuffer *fb,const char *cmdline)
{
    assert(cmdline && intel_gt_boot_gt_bootstrap_recipe(cmdline));
    intel_display_probe_boot(fb);
}
#endif
static void intel_display_backing_probe_boot(struct limine_framebuffer *fb)
{
    assert(fb==&panel && calls==4);
}
static void intel_cache_probe_boot(void) { assert(calls==5 && !display_access_allowed()); }
bool intel_early_seed_imported(void) { return step(3); }
static bool intel_display_probe_report(void) { return step(4); }
static bool intel_display_backing_probe_report(void) { return step(5); }
static bool intel_cache_probe_report(void) { return step(6); }
static bool intel_ggtt_window_probe_report(void) { assert(display_access_allowed()); return step(7); }
static bool intel_handoff_probe_report(void) { return step(8); }
static bool intel_gt_preflight_probe_report(void) { return step(9); }
static bool intel_gt_firmware_probe_report(void) { return step(10); }
#ifdef SRVROS_INTEL_GT_HANDOFF_ONLY
static int checks;
const char *intel_observation_finish(void)
{
    assert(calls==10);
    return fault==16?"smi-changed":"before-wake";
}
bool intel_observation_clean(void) { return fault!=10+(++checks); }
bool intel_gt_wake_retained(void) { return fault==13; }
static bool intel_display_hda_owner_retained(void) { return fault==15; }
#else
bool intel_gt_wake_probe_report(enum intel_gt_park_mode mode)
{
    struct display_access_token token;
    assert(mode==INTEL_GT_PARK_DEFAULT && display_access_acquire(42,&token));
    assert(display_access_pin(&token) && !display_access_release(&token,true));
    if (!step(11)) return false;
    return display_access_unpin(&token) && display_access_release(&token,true);
}
bool intel_gt_wake_retained(void) { return !step(12); }
static bool intel_display_hda_owner_retained(void) { return !step(13); }
static bool intel_window_handoff_clean(void) { return step(14); }
bool intel_early_seed_returned(void) { return step(16); }
#endif

#include "../kernel/src/drivers/intel_gt_early.inc"

int main(int argc,char **argv)
{
    assert(argc==3);
    fault=atoi(argv[2]);
    struct limine_firmware_type_response fw={.firmware_type=LIMINE_FIRMWARE_TYPE_EFI64};
    struct limine_framebuffer *fb=&panel;
    struct limine_framebuffer_response r={.framebuffer_count=1,.framebuffers=&fb};
    panel.address=&panel;
    framebuffer_request.response=&r;
    assert(!display_access_enter() && !early_select(argv[1]));
    intel_gt_bootstrap_firmware_request.response=&fw;
    r.framebuffer_count=2;
    assert(!early_select(argv[1]));
    r.framebuffer_count=1;
    test_serial=false;
    assert(!early_select(argv[1]));
    test_serial=true;
    assert(!early_select("") && early_select(argv[1]) && !early_select(argv[1]));
    assert(!display_access_allowed() && !intel_boot_claim(INTEL_BOOT_LEGACY,&gpu));
#ifdef SRVROS_INTEL_GT_HANDOFF_ONLY
    static const char *stops[]={"before-wake",NULL,NULL,"efi-seed","display","backing",
                                "cache","window","handoff","preflight","firmware"};
    bool clean=!fault || (fault>=3 && fault<=10) || fault==16;
    assert(early_takeover()==clean && !early_takeover());
    assert(display_access_enter()==clean);
    if(clean) {
        assert(!strcmp(early_stop,fault==16?"smi-changed":stops[fault]));
        assert(calls==(fault && fault<10?fault:10));
        display_access_leave();
    }
#else
    assert(early_takeover()==!fault && !early_takeover());
    assert(calls==(fault?fault:16) && display_access_enter()==!fault);
    if (!fault) display_access_leave();
#endif
    return 0;
}
