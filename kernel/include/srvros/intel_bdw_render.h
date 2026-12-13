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
/* Inspect the indirect-batch save, policy readback and ring completion
 * after retiring the context and synchronizing its RAM. The caller owns
 * submission, initial zero checks, live bank reads and the traffic hold.
 * This is local execution evidence only, never peer or GAM completion. */
bool intel_bdw_render_flush_observed(const struct bdw_render_config *, const volatile void *,
                                     uint64_t descriptor, const uint32_t restored[8]);

/* Private RCS backend. The owner supplies a separate address space, one
 * writable page per used seed slot and a read-only batch. No GGTT commands. */
enum { BDW_PRIVATE_BATCH_VA=0x4000000, BDW_PRIVATE_FLUSH_LINES=24*64,
       BDW_PRIVATE_FLUSH_WORDS=6*BDW_PRIVATE_FLUSH_LINES+2 };
struct bdw_private_flush { uint32_t words[BDW_PRIVATE_FLUSH_WORDS]; };
bool intel_bdw_private_flush_build(struct bdw_private_flush *,uint64_t);
bool intel_bdw_private_flush_valid(const struct bdw_private_flush *,uint64_t);
bool intel_bdw_private_flush_page(unsigned,const uint64_t [512],uint64_t);
#endif
