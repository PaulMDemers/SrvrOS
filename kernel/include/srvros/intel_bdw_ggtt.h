#ifndef SRVROS_INTEL_BDW_GGTT_H
#define SRVROS_INTEL_BDW_GGTT_H
#include <srvros/scanout_transfer.h>
#include <srvros/intel_gt_access.h>

/* Engine submission, WiDi ring, wireless video and wireless audio pages. */
#define BDW_SUBMISSION_PORT_COUNT 8u
extern const uint32_t intel_bdw_submission_ports[BDW_SUBMISSION_PORT_COUNT];

/* Air7,2 inherits active Pipe A with wireless video fused off. */
static inline bool intel_bdw_air_wireless_video_disabled(uint32_t strap)
{
 return (strap&(1u<<20)) && !(strap&((1u<<31)|(1u<<30)|(1u<<26)));
}

struct intel_bdw_ggtt_page {
 uint64_t physical,gpu_address,original,replacement;
 uint32_t index,mmio_offset;
};

struct intel_bdw_ggtt_span {
    uint64_t physical;
    uint32_t first, pages, matches, aliases;
};

/* Count exact present entries inside a known span and physical aliases
 * elsewhere in a caller's table walk. This observes PTEs, not cached
 * translations, in-flight memory traffic, or write authority. */
void intel_bdw_ggtt_observe_span(struct intel_bdw_ggtt_span *, uint32_t index, uint64_t pte);

/* Plan one absolute GGTT index in the full captured interval. Check the
 * entire interval against the aperture and inherited fence before indexing. */
bool intel_bdw_ggtt_plan_entry(const struct scanout_transfer_manifest *,
                               uint32_t index, uint64_t physical, struct intel_bdw_ggtt_page *);
/* GPU-only address encoding. The caller supplies the verified table bound
 * in entries and independently proves the live driver loan. No BAR2 alias. */
bool intel_bdw_ggtt_plan_gpu_entry(const struct scanout_transfer_manifest *, uint32_t address_pages,
                                   uint32_t index, uint64_t physical, struct intel_bdw_ggtt_page *);

/* Check every CPU-aperture translation for a possible alias of a private
 * low-memory span on the 39-bit Broadwell host, including its fetch tail.
 * The provider keeps the table
 * read-only and its writers excluded across the sweep. This check does
 * not drain earlier translations or isolate direct DMA to the backing. */
bool intel_bdw_ggtt_aperture_clear(uint64_t aperture_bytes, uint64_t physical, uint32_t pages,
                                  void *ctx, bool (*held)(void *),
                                  bool (*read)(void *, uint32_t index, uint64_t *));
/* Check all entries of the Air's 8 MiB table, including GPU-only addresses. */
bool intel_bdw_ggtt_table_clear(uint64_t ggtt_bytes, uint64_t physical, uint32_t pages,
                               void *ctx, bool (*held)(void *),
                               bool (*read)(void *, uint32_t, uint64_t *));

#ifdef SRVROS_PRO121_DESKTOP_MODEL
#if !__STDC_HOSTED__ || defined(SRVROS_AIR71_SCANOUT)
#error Pro high physical addressing is restricted to the host simulation
#endif
/* Only the simulated Pro pair uses high backing. Preserve the final GPU
 * guard page and keep the ordinary native planner and alias checks narrow. */
bool intel_bdw_model_pro121_entry(const struct scanout_transfer_manifest *, uint32_t index,
                                  uint64_t physical, struct intel_bdw_ggtt_page *);
bool intel_bdw_model_pro121_clear(uint64_t ggtt_bytes, uint64_t physical, uint32_t pages,
                                  void *ctx, bool (*held)(void *),
                                  bool (*read)(void *, uint32_t index, uint64_t *));
#endif

/* Pure one-page encoding for private, aligned addresses below 4 GiB.
 * It retains the exact original word and rejects the protected fence.
 * The caller still needs live ownership, RAM/cache admission and completion. */
bool intel_bdw_ggtt_page_plan(const struct scanout_transfer_manifest *,
                            uint64_t physical,struct intel_bdw_ggtt_page *);
/* The caller pins an exclusive UC mapping and holds the hardware readers.
 * Readback orders the QWord store. Translation invalidation remains separate. */
enum intel_gt_write intel_bdw_ggtt_exchange(volatile uint64_t *pte,
                                            uint64_t expected, uint64_t replacement);
#endif
