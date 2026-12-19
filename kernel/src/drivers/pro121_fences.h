#ifndef PRO121_FENCES_H
#define PRO121_FENCES_H
#include "pro121_backing.h"

/* Page units, half-open. Round the image and its 128 translations up
 * together to the Broadwell 256 KiB surface alignment. */
enum { P121_ALIGN=64, P121_SPAN=(PRO121_TOTAL+63)&~63, P121_APERTURE=65536,
       P121_MAX_STOLEN=131072, P121_MAX_TABLE=1048576 };
struct pro121_window {
    unsigned first,end,stride,y;
};
struct pro121_layout {
    struct pro121_window windows[INTEL_BACKING_FENCES];
    unsigned enabled,primary,entries,usable,first,longest,readers,aux;
    /* Evidence only. Graphics-memory offsets are relative to stolen_base. */
    uint32_t psr_control,psr_status;
    unsigned run_gpu,run_data,span_gpu,span_data;
    unsigned passes,maps,reads[2],retained,reason;
    uint64_t elapsed[2];
};
/* Boot-only scratch. Store aperture entries exactly and saturating alias
 * counts for every graphics-reserved page, including off-aperture mappings. */
struct pro121_scan {
    uint64_t aperture[P121_APERTURE];
    uint8_t uses[2][P121_MAX_STOLEN];
    uint32_t state[43];
};
void pro121_clear_words(struct pro121_backing *);
bool pro121_read_for_scan(struct pro121_backing *,const struct intel_capture_result *,const struct intel_backing_io *);
enum { P121_PRIVATE_BANDS=6 };
struct pro121_watch {
    uint64_t base[P121_PRIVATE_BANDS],end[P121_PRIVATE_BANDS];
    unsigned hits;
    /* Compare exact PTEs, never publish physical addresses. */
    unsigned passes,slot,samples,changed,zeros[4];
    uint64_t original;
    /* Optional boot-only full-table baseline, wiped by the trial. */
    uint64_t *baseline;
    unsigned entries,drift;
};
bool pro121_scan_watched(struct pro121_layout *,struct pro121_scan *,
                         const struct pro121_backing *,const struct intel_capture_result *,
                         const struct intel_backing_io *,struct pro121_watch *);
bool pro121_scan_fences(struct pro121_layout *,struct pro121_scan *,
                        const struct pro121_backing *,const struct intel_capture_result *,
                        const struct intel_backing_io *);
#endif
