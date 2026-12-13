/* No GGTT binding. The protected frame loan temporarily backs a candidate
 * indirect batch and register save page. Scrub both before reusing RAM. */
#include <srvros/intel_bdw_bcs_context.h>
static struct {
    bool selected, drained, started, verified, scrubbed;
    uint64_t begin, end;
    unsigned checks;
} peer_rcs;

static bool peer_rcs_stage(void *ctx, void *base, bool (*held)(void *),
                           bool (*flush)(void *, uint32_t))
{
    struct intel_bdw_rcs_indirect batch;
    if (!peer_rcs.selected || !peer_rcs.drained || peer_rcs.started || !base || !held || !flush ||
        (uintptr_t)base % 4096 || (uintptr_t)base > UINTPTR_MAX-6*4096 ||
        !held(ctx) || !intel_bdw_rcs_indirect_build(PEER_UPPER_FIRST,32,&batch) ||
        batch.pointer != 0xffa04002 || batch.words[3] != 0xffa05100 ||
        batch.words[16] != batch.words[3]) return false;
    peer_rcs.started = true;
    void *pages = (uint8_t *)base + 4*4096;
    volatile uint32_t *words = pages;
    for (unsigned pass=0; pass<2; ++pass) {
        if (!held(ctx)) return false;
        for (unsigned i=0; i<2048; ++i)
            words[i] = !pass && i<32 ? batch.words[i] : 0;
        if (!held(ctx) || !flush(pages,2*4096) || !held(ctx)) return false;
        for (unsigned i=0; i<2048; ++i)
            if (words[i] != (!pass && i<32 ? batch.words[i] : 0)) return false;
        if (!held(ctx)) return false;
        if (!pass) peer_rcs.verified = true;
        else peer_rcs.scrubbed = true;
    }
    return true;
}
