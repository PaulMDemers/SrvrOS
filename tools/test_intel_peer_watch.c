#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <srvros/intel_bdw_frame_owner.h>

#define BDW_EDP_BACKING_PAGES 1484u
#define PEER_UPPER_PTE 0xffd000u
#define PEER_TILE_PTE 0x808400u
#define INTEL_GT_REQUEST 1
#define INTEL_GT_ACK 2
static struct bdw_frame_owner peer_owner;
static struct edp_adapter { unsigned smi; } adapter = {12};
static struct { unsigned smi; } peer_proxy = {12};
struct peer_cold_sample { unsigned core[2],request[2],ack[2],residency; };
static struct { struct peer_cold_sample cold[3]; } peer_graphics;
static unsigned peer_trial, edp_span_drain, calls, fail, words, bad_word;
static uint64_t clock_us;
static bool unavailable, vary;
static uint32_t request = 0x10000, ack;
static bool flip_mask;
static uint32_t core = 0x40800000;
static bool good(void) { return ++calls != fail; }
static unsigned edp_smi(void) { return good() ? 12 : 13; }
static uint64_t now(void *ctx) { (void)ctx; return ++clock_us; }
static bool peer_active_root_held(void) { return good(); }
static bool peer_fenced_geometry(struct edp_adapter *a) { return a == &adapter && good(); }
static bool peer_remap_read(void *ctx, unsigned offset, uint32_t *out)
{
    assert(ctx == &peer_trial && (offset == 0x2c || offset == 0x10c));
    *out = offset == 0x2c ? 0x28000000 : 0x12030000;
    if (!good()) *out ^= 1;
    return true;
}
static bool edp_span_drain_read(void *ctx, unsigned offset, uint32_t *out)
{
    assert(ctx == &edp_span_drain);
    *out = offset == 0x2c ? 0x08000000 : offset == 0x50c ? 0x12030000 : 0;
    if (!good()) *out ^= 1;
    return true;
}
static bool edp_read(struct edp_adapter *a, unsigned offset, uint32_t *out)
{
    if (unavailable) return false;
    assert(a == &adapter);
    *out = offset == 1 ? request : offset == 2 ? ack : offset == 0x138060 ? core : 17;
    if (flip_mask && offset == INTEL_GT_REQUEST) request ^= 0x10000;
    if (vary && offset == 0x138060) core += 1u << 30;
    if (!good()) *out ^= 1;
    return true;
}
static bool peer_pair_matches(struct edp_adapter *a, unsigned offset, uint64_t expected)
{
    const unsigned i = words/2;
    assert(a == &adapter && offset == ((words&1) ? PEER_TILE_PTE : PEER_UPPER_PTE)+8*i);
    assert(expected == ((words&1) ? 0x8d081001ull+i*4096ull : 0x8c001001ull));
    return ++words != bad_word;
}
#define console_printf(...) ((void)0)
#include "../kernel/src/drivers/intel_peer_watch.inc"

static bool sample(void *ctx,struct bdw_frame_binding *b)
{
    *b = (struct bdw_frame_binding){1,2,4096,8192,3,4,12288,10,20,30,10000};
    return peer_watch_live(ctx);
}
static bool work(struct bdw_frame_owner *o)
{
    for (unsigned n=0; n<64; ++n)
        if (!bdw_frame_held(o,o->phase)) return false;
    return peer_watch_close(o);
}
static void run(unsigned fault, unsigned word)
{
    peer_trace_selected = true;
    memset(&peer_trace,0,sizeof(peer_trace));
    memset(&peer_owner,0,sizeof(peer_owner));
    memset(&peer_watch,0,sizeof(peer_watch));
    peer_watch.selected = true;
    fail = fault;
    bad_word = word;
    clock_us = 100;
    words = calls = 0;
    bool ok = bdw_frame_takeover(&peer_owner,&adapter,now,sample,work,work,work);
    assert(ok == (!fault && !word));
    if (ok) {
        assert(peer_watch.phases == 15 && peer_watch.checks == peer_owner.checks+1);
        assert(peer_watch.rounds >= (peer_watch.checks+63)/64+2);
        assert(peer_watch.pairs == 1484 && peer_watch.end > peer_owner.planned);
    } else {
        assert(peer_watch.fault && peer_owner.phase == BDW_FRAME_REFUSED);
        assert((peer_watch.fault == 16) == (peer_trace.step != 0));
        if (peer_trace.step) {
            assert(peer_trace.valid && peer_trace.expected != peer_trace.observed);
            assert(peer_trace.phase == peer_owner.failed && peer_trace.sample == peer_watch.checks+1);
            assert(peer_trace.at == clock_us && peer_trace.step <= 5);
        }
        unsigned previous = calls;
        assert(!peer_watch_live(&adapter) && calls == previous);
        if (word) assert(words == word && peer_watch.pairs == (word-1)/2);
    }
}
int main(void)
{
    peer_graphics.cold[2] = (struct peer_cold_sample){
        {0x40800000,0x40800000},{0x10000,0x10000},{0,0},17};
    run(0,0);
    peer_watch_report();
    unsigned count = calls;
    for (unsigned n=1; n<=count; ++n) run(n,0);
    for (unsigned n=1; n<=2968; ++n) run(0,n);
    const unsigned regs[] = {INTEL_GT_REQUEST,INTEL_GT_ACK,0x138060,0x138108,0x34};
    const unsigned expected[] = {0x10000,0,0x40800000,17,12};
    for (unsigned i=0; i<5; ++i) {
        for (unsigned missed=0; missed<=(i!=4); ++missed) {
            memset(&peer_trace,0,sizeof(peer_trace));
            peer_owner.phase = BDW_FRAME_DRAW;
            peer_watch.checks = 4;
            unavailable = missed;
            fail = calls+1;
            assert(!peer_watch_compare(&adapter,i+1,regs[i],expected[i]));
            assert(peer_trace.sample == 5 && peer_trace.phase == BDW_FRAME_DRAW);
            assert(peer_trace.step == i+1 && peer_trace.reg == regs[i]);
            assert(peer_trace.valid == !missed && peer_trace.expected == expected[i]);
            assert(peer_trace.observed == (missed ? 0 : (expected[i]^1)));
            assert(!peer_watch_compare(&adapter,1,INTEL_GT_REQUEST,0x3333));
            assert(peer_trace.step == i+1 && peer_trace.expected == expected[i]);
        }
    }
    unavailable = false;
    fail = 0;
    for (unsigned i=0; i<4; ++i) {
        core = 0x00800000u | (i << 30);
        assert(peer_core_admitted(core) == (i == 1));
        assert(peer_watch_compare(&adapter,3,0x138060,0x40800000) == (i == 1));
    }
    peer_signals.selected = true;
    for (unsigned i=0; i<4; ++i) {
        const uint32_t good_word = 0x00800000u | (i << 30);
        core = good_word;
        assert(peer_core_admitted(core));
        assert(peer_watch_compare(&adapter,3,0x138060,0x40800000));
        for (unsigned bit=0; bit<30; ++bit) {
            core = good_word ^ (1u << bit);
            memset(&peer_trace,0,sizeof(peer_trace));
            assert(!peer_core_admitted(core));
            assert(!peer_watch_compare(&adapter,3,0x138060,0x40800000));
            assert(peer_trace.valid && peer_trace.observed == core && peer_trace.step == 3);
        }
        assert(peer_signals.counts[i] == 1);
    }
    memset(peer_signals.counts,0,sizeof(peer_signals.counts));
    peer_graphics.cold[2].core[0] = 0xc0800000;
    peer_graphics.cold[2].core[1] = 0x80800000;
    core = 0x40800000;
    vary = true;
    run(0,0);
    unsigned total = 0;
    for (unsigned i=0; i<4; ++i) {
        assert(peer_signals.counts[i]);
        total += peer_signals.counts[i];
    }
    assert(total == peer_watch.checks);
    for (unsigned n=1; n<=count; ++n) run(n,0);
    for (unsigned n=1; n<=2968; ++n) run(0,n);
    assert(!peer_request_clear(0) && peer_request_clear(0x10000));
    peer_mask.selected = true;
    fail = 0;
    for (unsigned m=0; m<65536; ++m) {
        request = m << 16;
        assert(peer_request_clear(request));
        assert(peer_watch_compare(&adapter,1,INTEL_GT_REQUEST,0));
        for (unsigned i=0; i<16; ++i)
            assert(!peer_request_clear(request | (1u << i)));
    }
    assert(peer_mask.zero == 1 && peer_mask.nonzero == 65535 && peer_mask.seen == 0xffff);
    for (unsigned i=0; i<32; ++i) {
        ack = 1u << i;
        assert(!peer_watch_compare(&adapter,2,INTEL_GT_ACK,0));
        if (i >= 16) continue;
        memset(&peer_trace,0,sizeof(peer_trace));
        request = 0xffff0000u | (1u << i);
        assert(!peer_watch_compare(&adapter,1,INTEL_GT_REQUEST,0));
        assert(peer_trace.valid && peer_trace.observed == request && !peer_trace.expected);
    }
    request = ack = 0;
    peer_graphics.cold[2].request[0] = peer_graphics.cold[2].request[1] = 0;
    peer_mask.zero = peer_mask.nonzero = peer_mask.seen = 0;
    flip_mask = true;
    run(0,0);
    assert(peer_mask.zero && peer_mask.nonzero && peer_mask.seen == 1);
    assert(peer_mask.zero + peer_mask.nonzero == peer_watch.checks);
    for (unsigned n=1; n<=count; ++n) run(n,0);
    for (unsigned n=1; n<=2968; ++n) run(0,n);
    puts("PASS all forcewake masks, active requests, full ACK and changing write masks");
    puts("PASS GT signal combinations, 120 core faults and moving signals throughout rollback");
    printf("PASS Air DMA and wake monitor, %u live faults, 2968 destination faults\n",count);
}
