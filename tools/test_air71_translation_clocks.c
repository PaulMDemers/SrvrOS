/* Link the actual Air7,1 kernel objects into a non-PIE x86-64 host test.
 * The guard refuses before any register access. This detects a timing
 * policy mismatch that recompiling both sources with host flags hides. */
#include <assert.h>
#include <stdlib.h>
#include <srvros/intel_vtd_drain.h>
#include <srvros/intel_ggtt_invalidate.h>

static uint64_t now(void *ctx) { return *(uint64_t *)ctx; }
static bool vtd_stop(void *ctx, const struct intel_vtd_drain_source *s) {
    assert(ctx == s->binding.provider);
    return false;
}
static bool ggtt_stop(void *ctx, const struct intel_ggtt_invalidate_source *s) {
    assert(ctx == s->binding.provider);
    return false;
}
static bool no_read(void *ctx, uint32_t off, uint32_t *word) {
    (void)ctx; (void)off; (void)word; abort();
}
static enum intel_gt_write no_write(void *ctx, uint32_t off, uint32_t word) {
    (void)ctx; (void)off; (void)word; abort();
}
static void no_pause(void *ctx) { (void)ctx; abort(); }

int main(void) {
    const uint64_t limits[]={INTEL_DIAGNOSTIC_PREPARE_US, INTEL_DIAGNOSTIC_GT_TOTAL_US,
                             INTEL_DIAGNOSTIC_HDA_US, INTEL_DIAGNOSTIC_OUTER_US};
    for (unsigned i=0; i<4; i++) for (unsigned over=0; over<=1; over++) {
        uint64_t at=limits[i]+1+over;
        uint64_t prep=i==0 ? 1 : at, gt=i<=1 ? 1 : at, hda=i<=2 ? 1 : at;
        struct intel_vtd_drain v={0};
        struct intel_vtd_drain_source vs={.object=&vs,.binding={
            &v,&at,&vs,4096,1,1,INTEL_VTD_DRAIN_HASH,INTEL_VTD_DRAIN_UNIT,
            prep,gt,hda,1,0x8086,0x1626}};
        struct intel_vtd_drain_io vi={&at,vtd_stop,no_read,no_write,now,no_pause};
        assert(!intel_vtd_drain_run(&v,&vs,vi));
        assert(v.reason==(over ? VTD_DRAIN_CLOCK : VTD_DRAIN_GUARD));
        assert(v.clock_reason==(over ? VTD_DRAIN_PREPARE_EXPIRED+i : 0));

        struct intel_ggtt_invalidate g={0};
        struct intel_ggtt_invalidate_source gs={.object=&gs,.binding={
            &g,&at,&gs,4096,1,1,0xc0000000,0x200000,prep,gt,hda,1,0x8086,0x1626}};
        struct intel_ggtt_invalidate_io gi={&at,ggtt_stop,no_read,no_write,now};
        assert(!intel_ggtt_invalidate_run(&g,&gs,gi));
        assert(g.reason==(over ? GGTT_INVALIDATE_CLOCK : GGTT_INVALIDATE_GUARD));
        assert(g.clock_reason==(over ? GGTT_INVALIDATE_PREPARE_EXPIRED+i : 0));
    }
}
