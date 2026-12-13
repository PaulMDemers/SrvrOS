#ifndef SRVROS_INTEL_BDW_RENDER_H
#define SRVROS_INTEL_BDW_RENDER_H
#include <stdint.h>
#include <stdbool.h>

/* Air7,2 only. Software reservation above GMADR, below bit 29 of RING_START.
 * No GPU mapping or ELSP authority is created by these CPU operations. */
enum { BDW_RENDER_FIRST = 65536, BDW_RENDER_PAGES = 32, BDW_RENDER_BYTES = 32*4096 };
struct bdw_render_config {
    uint64_t physical, marker;
    uint32_t first, context_id;
};
bool intel_bdw_render_build(const struct bdw_render_config *, volatile void *, uint64_t *);
bool intel_bdw_render_verify(const struct bdw_render_config *, const volatile void *, uint64_t);
#endif
