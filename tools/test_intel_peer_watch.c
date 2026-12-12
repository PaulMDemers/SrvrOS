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
    assert(a == &adapter);
    *out = offset == 1 ? 0x10000 : offset == 2 ? 0 : offset == 0x138060 ? 0x40800000 : 17;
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
        assert(!peer_watch_live(&adapter));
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
    printf("PASS Air DMA and wake monitor, %u live faults, 2968 destination faults\n",count);
}
