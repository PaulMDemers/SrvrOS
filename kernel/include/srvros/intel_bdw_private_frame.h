#ifndef SRVROS_INTEL_BDW_PRIVATE_FRAME_H
#define SRVROS_INTEL_BDW_PRIVATE_FRAME_H

#include <stdbool.h>
#include <stdint.h>

#define BDW_PRIVATE_PAGES 1484u
#define BDW_PRIVATE_PIXELS (1440u * 900u)

struct bdw_private_result {
    uint64_t digest;
    uint32_t copied, flushed, verified;
};

/* A diagnostic for reserved CPU RAM, without a GPU mapping. The caller
 * maintains the same backing and exclusion until the remapper is restored.
 * A failure can leave a partial image. Never publish or recycle that span. */
bool intel_bdw_private_frame(struct bdw_private_result *, uint32_t *stage,
    void *destination, uint64_t bytes, void *ctx, bool (*held)(void *),
    bool (*flush)(void *, void *, uint32_t));
/* Decode an existing image without drawing, flushing or repairing it. */
bool intel_bdw_private_verify(struct bdw_private_result *, const void *image,
    uint64_t bytes, void *ctx, bool (*held)(void *));
/* Fixed Air7,1 layout, with the same 128-page translation tail. */
#define BDW_AIR71_PRIVATE_PAGES 1184u
#define BDW_AIR71_PRIVATE_PIXELS (1366u * 768u)
bool intel_bdw_air71_private_frame(struct bdw_private_result *, uint32_t *stage,
    void *destination, uint64_t bytes, void *ctx, bool (*held)(void *),
    bool (*flush)(void *, void *, uint32_t));
/* Decode an existing image without drawing, flushing or repairing it. */
bool intel_bdw_air71_private_verify(struct bdw_private_result *, const void *image,
    uint64_t bytes, void *ctx, bool (*held)(void *));
#endif
