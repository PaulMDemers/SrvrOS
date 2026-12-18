#ifndef PRO121_BACKING_H
#define PRO121_BACKING_H
#include <srvros/intel_display_backing.h>

/* 1600 X-tiled rows at pitch 10240, plus Broadwell PRI_SURF translation tail.
 * Separate boot-only storage. Never pass this observation to an Air owner. */
enum { PRO121_IMAGE=4000, PRO121_TAIL=128, PRO121_TOTAL=PRO121_IMAGE+PRO121_TAIL };
struct pro121_backing {
    struct intel_backing_result audit;
    uint64_t words[PRO121_TOTAL];
    unsigned tail_present[2],tail_stolen[2];
};
bool pro121_read_backing(struct pro121_backing *,const struct intel_capture_result *,
                         const struct intel_backing_io *);
#endif
