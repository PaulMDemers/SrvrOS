#pragma once
#include <stdbool.h>
#include <stdint.h>
/* Exact Air6,1 pilot. No writer/data mapping/adoption API. All unknown
 * reference-count/full-swizzle/ownership facts stay unresolved, even on status 1. */
#define HWB_PTES 1536u
#define HWB_FENCES 16u
#define HWB_FENCES_MAX 32u
#define HWB_WORDS 50u
#define HWB_LIMIT_US 100000u
#define HWB_MAPS 10u
#define HWB_COLOR 0x0000080808100801ull
enum hwb_field {
 HW_GPU,HW_REV,HW_SUB,HW_MMIO_LO,HW_MMIO_HI,HW_AP_LO,HW_AP_HI,HW_CMD,HW_PM,
 HW_HOST,HW_GGC,HW_BDSM,HW_BGSM,HW_TOLUD,HW_GPU_GGC,HW_GPU_BDSM,HW_PCH,HW_DISPARB,
 HW_CONTROL,HW_STRIDE,HW_LINOFF,HW_SURF,HW_OFFSET,HW_SOURCE,HW_LIVE,HW_CONTROL2,HW_SURF2,
 HW_WELL0,HW_WELL1,HW_WELL2,HW_WELL3,HW_FB_COUNT,HW_VA,HW_PA,HW_WIDTH,HW_HEIGHT,
 HW_PITCH,HW_SPAN,HW_MEM_BASE,HW_MEM_LEN,HW_MEM_TYPE,HW_PAGES,HW_ENTRIES,HW_BPP,
 HW_COLOR,HW_CLASS,HW_CONTIG,HW_MMIO_SAFE,HW_FIRMWARE,HW_STOLEN_RESERVED
};
struct hwb_endpoint {uint64_t v[HWB_WORDS];};
struct hwb_sample {
 struct hwb_endpoint endpoint;
 uint64_t begin,end,hash,fence[HWB_FENCES_MAX];
 uint32_t reads,count,present,stolen,pte[HWB_PTES],tilectl;
};
struct hwb_result {
 uint32_t status,maps,retained,count,version,fences;
 uint64_t offset,bytes,table_bytes,stolen_base,stolen_end;
 struct hwb_sample sample[2];
};
/* status 0 absent;1 observed only;2 identity/layout/config refused;3 endpoint
 * changed;4 mapping/read failed;5 clock/deadline;6 mapping retained;7 PTE changed. */
struct hwb_io {
 void *ctx;
 bool linux_fences; /* Exact Haswell Linux-model 32-row experiment only. */
 bool cpu_control; /* Explicit v2/v3 only; one raw TILECTL word per pass. */
 bool (*endpoint)(void *,struct hwb_endpoint *);
 bool (*map)(void *,uint32_t);
 bool (*unmap)(void *);
 bool (*read)(void *,uint32_t,uint32_t *);
 uint64_t (*now)(void *);
 void (*progress)(void *,unsigned);
};
bool hwb_capture(struct hwb_result *,const struct hwb_io *);
enum hsw_range_trial {HSW_RANGE_NONE, HSW_RANGE_SURVEY, HSW_RANGE_SWEEP, HSW_RANGE_OWNERSHIP,
                      HSW_RANGE_ENGINE_PREREQS, HSW_RANGE_FORCEWAKE, HSW_RANGE_ENGINE_DRAIN,
                      HSW_RANGE_EXCLUSION_AUDIT, HSW_RANGE_HANDOFF_AUDIT, HSW_RANGE_REQUESTER_HOLD,
                      HSW_RANGE_RESET_FREE_AUDIT, HSW_RANGE_ENGINE_HOLD, HSW_RANGE_BLITTER_PROVIDER,
                      HSW_RANGE_COMPLETION_PAGE};
bool platform_haswell_backing_run(bool cpu_control,bool linux_fences,bool candidate_slot,bool access,
                                 bool boot_slot,enum hsw_range_trial range);
#define HSW_VBLANK_SERIES_PASSES 12u
#define HSW_VBLANK_RETRY_PASSES 4u
enum hsw_vblank_trial {
    HSW_VBLANK_TIMING, HSW_VBLANK_COPY, HSW_VBLANK_SERIES, HSW_VBLANK_RETRY,
    HSW_VBLANK_ROW_TIMING, HSW_VBLANK_SHARED_CLOCK, HSW_VBLANK_COPY_LARGE
};
unsigned platform_haswell_vblank_passes(enum hsw_vblank_trial trial);
enum hsw_vblank_copy_result { HSW_VBLANK_COPY_FAILED, HSW_VBLANK_COPY_COMPLETE, HSW_VBLANK_COPY_LIMITED };
bool platform_haswell_vblank_prepare(enum hsw_vblank_trial trial);
bool platform_haswell_vblank_measure(unsigned phase);
enum hsw_vblank_copy_result platform_haswell_vblank_copy(unsigned phase, uint64_t pid, enum hsw_vblank_trial trial);
/* Diagnostic graphics syscall hook, after a successful upload with IRQs held. */
void platform_haswell_vblank_blit(uint64_t pid);
bool platform_haswell_present_arm(void);
void platform_haswell_present_bind(uint64_t pid);
bool platform_haswell_present_active(void);
int platform_haswell_present_claim(uint64_t pid);
void platform_haswell_present_release(void);
int platform_haswell_present_copy(uint64_t pid, const uint16_t *spans, unsigned count, const uint32_t *pixels);
bool platform_haswell_present_finish(void);
/* Only the isolated VT-d audit calls these. No requester mutations. */
bool platform_haswell_live_requester(void);
bool platform_haswell_live_slot(bool sampler_saved);
