/* First RCS image for an existing linear span. This diagnostic owns no
 * stolen-memory writer and must never publish the descriptor. */
#include <srvros/intel_bdw_rcs_seed.h>
_Static_assert(BDW_SEED_FIRST==BDW_EXISTING_SLOT && BDW_SEED_PHYSICAL==BDW_EXISTING_PHYSICAL &&
    BDW_SEED_SPAN<=BDW_EXISTING_PAGES && BDW_SEED_FIRST+BDW_SEED_SPAN<BDW_RENDER_FIRST,
    "pre-mapped bootstrap outside the render reservation");
static struct {
    struct scanout_interval loan;
    struct bdw_rcs_seed config;
    struct bdw_seed_image image;
    uint64_t serial, parent, descriptor;
    unsigned checks;
    bool released;
} gt_seed;
static const struct scanout_space_range gt_seed_span={BDW_SEED_FIRST,BDW_SEED_SPAN};

static bool gt_seed_live(void)
{
    return !gt_seed.released && gt_seed.loan.lender==&boot_surface.interval &&
        gt_seed.parent==boot_surface.serial && boot_surface_reserved() &&
        intel_bdw_seed_reserved(&gt_seed.loan,&gt_bootstrap_native,gt_seed.serial,gt_seed.parent);
}

static bool gt_seed_prepare(void)
{
    if (gt_seed.serial || !boot_surface_scan.sample[0].complete || !boot_surface_reserved() ||
        !command_ram_owned() || !intel_bdw_blitter_verify(&command_slots.image) ||
        !scanout_interval_borrow_driver(&gt_seed.loan,&boot_surface.interval,
            &gt_bootstrap_native,gt_seed_span)) return false;
    gt_seed.serial=gt_seed.loan.serial;
    gt_seed.parent=boot_surface.serial;
    gt_seed.config=(struct bdw_rcs_seed){
        .pdp0=command_slots.physical+4096ull*(GT_COMMAND_PAGES+BDW_PRIVATE_PD),
        .marker=bdw_seed_marker(gt_device.epoch+1,gt_seed.serial),.context_id=2};
    return gt_seed_live() && intel_bdw_seed_build(&gt_seed.config,&gt_seed.image,&gt_seed.descriptor);
}

static bool gt_seed_check(unsigned phase)
{
    if (phase>2 || phase!=gt_seed.checks || !gt_seed_live() ||
        !boot_surface_scan.sample[phase].complete || !command_ram_owned() ||
        !intel_bdw_blitter_verify(&command_slots.image) || !bootstrap_tick() ||
        !bootstrap_smi_check(BOOT_SMI_ENGINE)) return false;
#ifdef SRVROS_INTEL_DISPLAY_HOST_TEST
    intel_display_test_seed(phase);
#endif
    if (!gt_seed_live() || gt_seed.config.marker!=bdw_seed_marker(gt_device.epoch+1,gt_seed.serial) || gt_seed.config.context_id!=2 ||
        gt_seed.config.pdp0!=command_slots.physical+4096ull*(GT_COMMAND_PAGES+BDW_PRIVATE_PD) ||
        !intel_bdw_seed_verify(&gt_seed.config,&gt_seed.image,gt_seed.descriptor) ||
        !bootstrap_smi_check(BOOT_SMI_ENGINE) || !bootstrap_tick()) return false;
    ++gt_seed.checks;
    return true;
}

static bool gt_seed_release(void)
{
    if (gt_seed.checks!=3 || !gt_seed_live()) return false;
    volatile uint32_t (*p)[BDW_SEED_WORDS]=gt_seed.image.page;
    for (unsigned i=0;i<BDW_SEED_SPAN;++i)
        for (unsigned j=0;j<BDW_SEED_WORDS;++j) p[i][j]=0;
    for (unsigned i=0;i<BDW_SEED_SPAN;++i)
        for (unsigned j=0;j<BDW_SEED_WORDS;++j) if (p[i][j]) return false;
    if (!gt_seed_live() || !bootstrap_tick() || !bootstrap_smi_check(BOOT_SMI_ENGINE)) return false;
    scanout_interval_release(&gt_seed.loan);
    gt_seed.released=!gt_seed_live();
    return gt_seed.released;
}
