#ifndef SRVROS_INTEL_BDW_PRESENT_BACKEND_H
#define SRVROS_INTEL_BDW_PRESENT_BACKEND_H

#include <srvros/intel_bdw_present.h>
#include <srvros/display_present.h>

struct intel_bdw_frame {
    const struct scanout_memory_layout *layout;
    const void *pixels;
    uint64_t bytes;
    uint32_t pitch;
    void (*checkpoint)(void *);
    void *checkpoint_context;
};

struct intel_bdw_present_provider {
    struct intel_bdw_present_config config;
    struct intel_bdw_present_io io;
    /* The CPU-visible inherited aperture address, independent of the real
     * physical backing described by the scanout profile. */
    uint64_t inherited_aperture;
    /* Publish the whole frame through the exact pinned CPU alias, make it
     * visible to the display and retire the writable alias. Use the supplied
     * checkpoint for bounded chunks when service can run safely. */
    bool (*publish_pixels)(void *,uint64_t physical,uint64_t bytes,const struct intel_bdw_frame *);
    /* One short, bounded wait for display progress between observations. */
    bool (*wait_step)(void *);
};

/* CPU0 and the display-access lease serialize registration. The original
 * device owner maintains both mapped buffers until detach or recovery. */
bool intel_bdw_present_attach(struct limine_framebuffer *,const struct display_access_token *,
    const struct intel_bdw_present_provider *);
bool intel_bdw_present_detach(const struct display_access_token *);

#endif
