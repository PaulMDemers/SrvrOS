/* Production route verifier and GGTT walker with synthetic register reads. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <srvros/intel_bdw_ggtt.h>
#include <srvros/intel_bdw_edp_baseline.h>

#define EDP_GPU_GGTT_BYTES 0x800000
#define EDP_CENSUS_END 65536
#define PEER_UPPER_FIRST 1047040
struct pci_device { unsigned bus, device, function; };
static struct pci_device host, gpu;
static struct edp_adapter {
    struct { struct { uint64_t cr3; struct pci_device *gpu; } common; } backing;
} adapter;
struct edp_dark_census { uint64_t begin,end; unsigned entries,maps,retired; bool complete; };
struct edp_live_census { unsigned guard_stage; struct { unsigned epoch; } cpu_guard; };
static struct { struct edp_live_census live; unsigned guard_epoch; } peer_graphics;
static struct {
    uint64_t identity_private, scanout_limit, scanout_hash;
    unsigned switch_step;
    struct { unsigned command; } scanout;
} peer_trial;
static struct { bool complete; unsigned passes; } peer_memory;
static struct { uint64_t end; } edp_span_drain;
static struct { uint64_t mmio_base; } result;
static struct { bool selected; } peer_rcs;
static unsigned fault, changed, pinned_reads;
static bool mapped;
static uint64_t tick;
static uint64_t now(void *ctx) { assert(!ctx); return ++tick; }
static unsigned peer_private_pages(void) { return 1484; }
static bool peer_active_root_held(void) { return fault!=1 || tick<1000; }
static bool peer_fresh_loan_held(void) { return fault!=2; }
static bool peer_identity_memory(void) { return fault!=3; }
static bool peer_display_bars_match(struct edp_adapter *a) { return a==&adapter && fault!=4; }
static bool peer_fenced_geometry(struct edp_adapter *a) { return a==&adapter && fault!=5; }
static bool edp_live_census_owner(struct edp_adapter *a,unsigned c) { return a==&adapter && c==7; }
static const struct pci_device *pci_device_at(unsigned n) { assert(!n);return &host; }
static uint32_t pci_read_config32(const struct pci_device *d, unsigned reg)
{
    if(d==&gpu) return reg==0x50?0x2c1:0x8c000001;
    switch(reg) {
    case 0:return 0x16048086;
    case 0x50:return 0x2c1;
    case 0xb0:return 0x8c000001;
    case 0xb4:return 0x8b800001;
    case 0xbc:return fault==6?0x90000000:0x90000001;
    default:assert(0);
    }
}
static bool vmm_reserved_guard_readonly_registers_held(const void *g,uint64_t root,const uint64_t *pa,unsigned n)
{
    assert(g && root && n==1 && !mapped && *pa>=0xc0800000);
    return fault!=7;
}
static uint64_t value(unsigned index)
{
    uint64_t word = index<16383 ? 0x8c001001ull + (index<<12) : 0x8c001001ull;
    return word ^ (index==changed ? 4096u : 0u);
}
static bool edp_read(struct edp_adapter *a,unsigned off,uint32_t *out)
{
    assert(a==&adapter && !mapped);
    unsigned i=(off-0x800000)/8;
    assert((i>=4096 && i<6144) || i>=1047040 || (peer_rcs.selected && i>=65536 && i<66048));
    *out=value(i) >> ((off&4)*8);
    if(fault==8 && pinned_reads==2)*out^=1;
    ++pinned_reads;
    return true;
}
static bool edp_lower_census_retire(struct edp_adapter *a,struct edp_dark_census *w)
{
    assert(a==&adapter);
    if(mapped)++w->retired;
    mapped=false;
    return true;
}
static bool edp_lower_census_read(struct edp_adapter *a,struct edp_dark_census *w,unsigned i,uint64_t *out)
{
    if(!(i%512)) {
        edp_lower_census_retire(a,w);
        mapped=true;
        ++w->maps;
    }
    assert(mapped);
    if(fault==9 && i==10000)peer_graphics.live.cpu_guard.epoch++;
    *out=value(i);
    ++w->entries;
    return true;
}
static void console_printf(const char *fmt,...) { assert(fmt); }
#define PEER_RENDER_PTE 0x880000u
#include "../kernel/src/drivers/intel_peer_route.inc"
static void reset(void)
{
    memset(&peer_route,0,sizeof peer_route);
    peer_graphics.live.cpu_guard.epoch=peer_graphics.guard_epoch=1;
    peer_route.matches[0]=1048576;
    peer_route.samples=4;
    tick=pinned_reads=0;
    assert(!mapped);
}
int main(void)
{
    adapter.backing.common.gpu=&gpu;
    adapter.backing.common.cr3=4096;
    peer_graphics.live.guard_stage=1;
    peer_trial.scanout.command=7;
    peer_trial.switch_step=3;
    peer_trial.identity_private=0x411000;
    peer_trial.scanout_hash=0xc9a9606e1812d325ull;
    peer_trial.scanout_limit=100000;
    peer_memory.complete=true;
    peer_memory.passes=3;
    result.mmio_base=0xc0000000;
    changed=UINT32_MAX;
    for(unsigned i=0;i<1048576;++i) assert(peer_route_match(0,i,value(i)));
    reset();
    assert(peer_route_close(&adapter) && pinned_reads==7*512*3 && !mapped);
    assert(!peer_route_close(&adapter));
    peer_route_report();
    peer_rcs.selected=true;
    reset();
    assert(peer_route_close(&adapter) && pinned_reads==8*512*3 && !mapped);
    assert(peer_route.walk.maps==2040 && peer_route.pinned==8);
    changed=65567;
    reset();
    assert(!peer_route_close(&adapter) && peer_route.mismatch==65568);
    changed=UINT32_MAX;
    peer_rcs.selected=false;
    for(fault=1;fault<=9;++fault) { reset(); assert(!peer_route_close(&adapter)); }
    fault=0;
    unsigned cases[]={0,4095,4096,4224,5707,6143,6144,16382,16383,65535,65536,1047040,1048575};
    for(unsigned i=0;i<sizeof(cases)/sizeof(*cases);++i) {
        changed=cases[i];
        reset();
        assert(!peer_route_close(&adapter) && peer_route.mismatch==changed+1 && peer_route.phase==1);
    }
    reset();
    peer_trial.scanout_limit=1000;
    assert(!peer_route_close(&adapter) && !mapped && !peer_route.mismatch);
    puts("PASS full Air destination layout, pinned boundaries, drift, guard loss, timeout");
}
