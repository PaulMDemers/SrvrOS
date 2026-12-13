#include <srvros/intel_bdw_scanout_mapping.h>
#include <srvros/intel_bdw_present_backend.h>
#include <srvros/display_access.h>

static struct {
    struct intel_bdw_present_provider provider;
    struct display_access_token exclusion;
    struct intel_bdw_present controller;
    struct scanout_pool epochs;
    void (*checkpoint)(void *);
    void *checkpoint_context;
    uint64_t sequence_floor;
    bool attaching,prepared,active,failed;
} display;

static bool available(void)
{
    return display.prepared && !display.failed;
}

static bool active(void)
{
    return display.active;
}

static bool open_controller(void)
{
    display.controller=(struct intel_bdw_present){0};
    const struct intel_bdw_present_provider *provider=&display.provider;
    return intel_bdw_present_open(&display.controller,&display.epochs,display.exclusion.owner,
        &provider->config,provider->io);
}

static bool prepare(uint64_t physical,uint32_t width,uint32_t height)
{
    const struct scanout_profile *profile=&display.provider.config.profile;
    if (physical!=display.provider.inherited_aperture || width!=profile->width || height!=profile->height ||
        !open_controller() || !intel_bdw_present_close(&display.controller))
        return false;
    display.prepared=true;
    return true;
}

static bool begin(void)
{
    if (!available() || display.active || !display_access_pinned(&display.exclusion)) return false;
    if (!open_controller()) {
        display.failed=true;
        return false;
    }
    display.active=true;
    return true;
}

static bool settle(void)
{
    for (unsigned poll=0;poll<2*BDW_FLIP_POLLS;poll++) {
        if (!display_access_pinned(&display.exclusion)) return false;
        enum bdw_flip_status status=intel_bdw_present_poll(&display.controller);
        if (status==BDW_FLIP_DONE) return true;
        if (status!=BDW_FLIP_WAIT) return false;
        if (display.checkpoint) display.checkpoint(display.checkpoint_context);
        if (!display_access_pinned(&display.exclusion) ||
            !display.provider.wait_step(display.provider.io.flip.ctx)) return false;
    }
    return false;
}

static bool end(void)
{
    if (!available() || !display_access_pinned(&display.exclusion)) return false;
    if (!display.active) return true;
    struct intel_bdw_present *controller=&display.controller;
    if (!intel_bdw_present_close(controller) ||
        (controller->lifetime.phase==SCANOUT_PENDING && !settle()) ||
        (controller->lifetime.state==SCANOUT_CLOSING &&
            (!intel_bdw_present_submit(controller) || !settle())) ||
        controller->lifetime.state!=SCANOUT_RETIRED) {
        display.failed=true;
        return false;
    }
    display.sequence_floor=display.provider.config.sequence_floor=controller->lifetime.serial;
    display.active=false;
    return true;
}

struct staging_image {
    const void *pixels;
    uint64_t bytes;
    uint32_t pitch;
};

static bool alias_held(const struct intel_bdw_cpu_alias *alias)
{
    return display_access_pinned(&display.exclusion) &&
        display.provider.held(display.provider.io.flip.ctx,alias) &&
        display_access_pinned(&display.exclusion);
}

static bool copy_checkpoint(void *ctx)
{
    if (display.checkpoint) display.checkpoint(display.checkpoint_context);
    return alias_held(ctx);
}

static bool publish(void *ctx,uint64_t physical,uint64_t bytes)
{
    const struct staging_image *frame=ctx;
    unsigned index=display.controller.lifetime.copy-1;
    if (index>=2 || !display_access_pinned(&display.exclusion)) return false;
    const struct scanout_memory *memory=display.provider.config.buffers[index].object;
    void *device=display.provider.io.flip.ctx;
    struct intel_bdw_cpu_alias alias={0};
    if (memory->physical!=physical || (uint64_t)memory->backing_pages*4096!=bytes ||
        !display.provider.acquire(device,physical,bytes,&alias) ||
        !alias.address || alias.physical!=physical || alias.bytes!=bytes || !alias_held(&alias))
        return false;
    return intel_bdw_scanout_copy_checked(&memory->layout,alias.address,bytes,
        frame->pixels,frame->bytes,frame->pitch,copy_checkpoint,&alias) &&
        display.provider.finish(device,&alias) && display_access_pinned(&display.exclusion);
}

static bool frame(const void *pixels,uint64_t pitch)
{
    if (!display.active || !available()) return false;
    const struct scanout_profile *profile=&display.provider.config.profile;
    uint64_t row_bytes=(uint64_t)profile->width*4;
    if (pixels && pitch>=row_bytes && pitch<=UINT32_MAX && display_access_pinned(&display.exclusion)) {
        struct staging_image image={.pixels=pixels,.pitch=(uint32_t)pitch,
            .bytes=pitch*(profile->height-1)+row_bytes};
        if (intel_bdw_present_copy(&display.controller,publish,&image) &&
            intel_bdw_present_submit(&display.controller) && settle()) return true;
    }
    if (!end()) display.failed=true;
    return false;
}

static void set_checkpoint(void (*checkpoint)(void *),void *ctx)
{
    display.checkpoint=checkpoint;
    display.checkpoint_context=checkpoint ? ctx : 0;
}

static const struct display_present_backend backend={
    .prepare=prepare,.available=available,.active=active,.begin=begin,
    .frame=frame,.end=end,.set_checkpoint=set_checkpoint,
};

bool intel_bdw_present_attach(struct limine_framebuffer *framebuffer,const struct display_access_token *exclusion,
    const struct intel_bdw_present_provider *provider)
{
    if (display.attaching || display.prepared || !display_access_pinned(exclusion) || !provider ||
        !provider->inherited_aperture || !(provider->config.route.control & (1u<<10)) ||
        !provider->acquire || !provider->held || !provider->finish || !provider->wait_step) return false;
    display.attaching=true;
    display.provider=*provider;
    display.exclusion=*exclusion;
    if (display.provider.config.sequence_floor<display.sequence_floor)
        display.provider.config.sequence_floor=display.sequence_floor;
    bool registered=display_present_prepare_owned(framebuffer,&backend,exclusion);
    display.attaching=false;
    if (registered) display.sequence_floor=display.provider.config.sequence_floor;
    else if (display.prepared) display.failed=true;
    return registered;
}

bool intel_bdw_present_detach(const struct display_access_token *exclusion)
{
    if (!display.prepared || display.active || display.failed ||
        !display_present_unprepare_owned(exclusion)) return false;
    display.prepared=false;
    display.provider=(struct intel_bdw_present_provider){0};
    display.exclusion=(struct display_access_token){0};
    return true;
}
