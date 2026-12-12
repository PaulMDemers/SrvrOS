#ifndef SRVROS_INTEL_BDW_PRESENT_BACKEND_H
#define SRVROS_INTEL_BDW_PRESENT_BACKEND_H

#include <srvros/intel_bdw_present.h>
#include <srvros/display_present.h>

struct intel_bdw_cpu_alias {
    void *address;
    uint64_t physical, bytes;
};

struct intel_bdw_present_provider {
    struct intel_bdw_present_config config;
    struct intel_bdw_present_io io;
    /* The CPU-visible inherited aperture address, independent of the real
     * physical backing described by the scanout profile. */
    uint64_t inherited_aperture;
    /* The provider owns an unswizzled X-tiled CPU mapping of exactly the
     * inactive allocation. Revalidate its identity, write lease and cache
     * policy across service windows. Finish makes all stores visible and
     * retires the alias. On any failure retain it for owner recovery. */
    bool (*acquire)(void *, uint64_t physical, uint64_t bytes, struct intel_bdw_cpu_alias *);
    bool (*held)(void *, const struct intel_bdw_cpu_alias *);
    bool (*finish)(void *, const struct intel_bdw_cpu_alias *);
    /* One short, bounded wait for display progress between observations. */
    bool (*wait_step)(void *);
};

/* CPU0 and the display-access lease serialize registration. The original
 * device owner maintains both mapped buffers until detach or recovery. */
bool intel_bdw_present_attach(struct limine_framebuffer *,const struct display_access_token *,
    const struct intel_bdw_present_provider *);
bool intel_bdw_present_detach(const struct display_access_token *);

#endif
