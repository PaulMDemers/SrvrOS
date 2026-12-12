/* Inject drift at every candidate slot and loss at every hold boundary. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <srvros/intel_peer_dma_control.h>
#define PEER_UPPER_PTE 0xffd000
#define BDW_EDP_BACKING_PAGES 1484
#define EDP_SPAN_PCI_LIMIT_US 100000
static struct edp_adapter { struct { struct { uint64_t cr3; } common; } backing; } adapter;
static struct { uint64_t pte[1]; } backing={{0x8c001001}};
static struct {
    struct { unsigned cpu_guard; } live;
    unsigned cold_samples;
    struct { uint64_t end; } cold[1];
} peer_graphics;
static struct {
    unsigned fresh_matches;
    uint64_t identity_arena, identity_irta[1];
    struct intel_peer_dma_control remap;
} peer_trial;
static struct { uint64_t begin, frame_deadline; } edp_span_drain;
static struct {
    bool complete, monitoring;
    uint64_t begin, end;
    unsigned pins, passes, matches, checks, ack;
} peer_memory;
static unsigned reads, fail, holds, lose, fault, drains;
static void console_printf(const char *s, ...) { assert(s); }
static bool peer_surface_guard(struct edp_adapter *a,uint16_t c)
{
    assert(a==&adapter && c==2);
    return ++holds!=lose;
}
static bool vmm_reserved_guard_readonly_registers_held(unsigned *g,uint64_t r,const uint64_t *p,unsigned n)
{
    assert(g==&peer_graphics.live.cpu_guard && !r && n==3);
    for(unsigned i=0;i<n;++i)assert(p[i]==0xc0ffd000ull+4096*i);
    return true;
}
static bool peer_pair_matches(struct edp_adapter *a,uint32_t offset,uint64_t expected)
{
    assert(a==&adapter && offset==PEER_UPPER_PTE+8*(reads%1484) && expected==0x8c001001);
    return ++reads!=fail;
}
static bool peer_identity_memory(void) { return fault!=1; }
static bool peer_fenced_held(uint16_t held) { return held==2; }
static uint64_t now(void *ctx) { assert(!ctx); return drains ? 300 : 200; }
bool intel_peer_dma_drain_memory(struct intel_peer_dma_control *owner,uint64_t irta)
{
    assert(peer_memory.monitoring && owner==&peer_trial.remap && irta==0x8afa7007 && !drains);
    ++drains;
    if(fault!=2)++owner->writes;
    if(fault!=3)++peer_memory.checks;
    owner->last=fault==4?301:250;
    return fault!=5;
}
static bool peer_remap_read(void *ctx,uint32_t off,uint32_t *out)
{
    assert(ctx==&peer_trial && off==0x10c && !peer_memory.monitoring);
    *out=fault==6?0x10030000:0x12030000;
    return fault!=7;
}
#include "../kernel/src/drivers/intel_peer_memory.inc"
static bool exercise(void)
{
    memset(&peer_memory,0,sizeof peer_memory);
    drains=holds=reads=0;
    peer_memory.pins=3;
    peer_trial.remap.writes=6;
    edp_span_drain.frame_deadline=fault==8?300:400;
    peer_graphics.cold[0].end=fault==9?201:199;
    peer_trial.remap.root=fault==10?0:0x401000;
    if(!peer_upper_sample(&adapter,2,0))return false;
    assert(!peer_upper_sample(&adapter,2,1));
    if(!peer_memory_drain(&adapter,2))return false;
    assert(!peer_memory_drain(&adapter,2));
    return peer_upper_sample(&adapter,2,1) && peer_upper_sample(&adapter,2,2);
}
int main(void)
{
    peer_trial.identity_arena=0x401000;
    peer_trial.identity_irta[0]=0x8afa7007;
    peer_trial.fresh_matches=1484;
    peer_graphics.cold_samples=1;
    edp_span_drain.begin=100;
    assert(exercise() && peer_memory.matches==4452 && drains==1 && !peer_memory.monitoring);
    peer_memory_report();
    const unsigned checks=holds;
    for(fail=1;fail<=4452;++fail)assert(!exercise());
    fail=0;
    for(lose=1;lose<=checks;++lose)assert(!exercise());
    lose=0;
    for(fault=1;fault<=10;++fault)assert(!exercise() && !peer_memory.monitoring);
    puts("PASS 4452 candidate faults, hold loss, stale completion, timeout and duplicate drain");
}
