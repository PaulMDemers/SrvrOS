/* Exercise the actual sole-root alias walker. Host table pointers require
 * the fixture's wider physical address width. Device addresses stay exact. */
#define SRVROS_VMM_ALIAS_FIXTURE_MAIN previous_inventory_main
#define result old_result
#include "test_vmm_alias_inventory.c"
#undef result
#define EDP_VA 0xffff800000000000ull
#define PEER_UPPER_PTE 0xffd000
#define PEER_ROUTE_FIRST 0x8c001001ull
#define BDW_EDP_BACKING_PAGES 1484
static struct edp_adapter {
    struct { struct { uint64_t cr3; } common; bool mapped; } backing;
    bool read_only, map_fault;
    unsigned mapped;
    uint32_t mmio_pages[30];
} device;
struct edp_live_census { unsigned guard_stage; struct { unsigned epoch; } cpu_guard; };
static struct { struct edp_live_census live; unsigned guard_epoch; } peer_graphics;
static struct {
    unsigned switch_step, scanout_limit;
    struct { unsigned command; } scanout;
    struct { struct vmm_alias_ram *ranges; unsigned count; } ram;
} peer_trial;
static struct { uint64_t mmio_base; } result;
static unsigned fault, accesses, fences;
static void peer_bar_fence(void) { ++fences; }
static uint64_t now(void *ctx) { assert(!ctx); return 2; }
static bool peer_bar_protected(void) { return fault != 1; }
static bool peer_active_root_held(void) { return fault != 2; }
static bool peer_fresh_loan_held(void) { return fault != 3; }
static bool peer_display_bars_match(struct edp_adapter *a) { return a == &device && fault != 4; }
static bool edp_live_census_owner(struct edp_adapter *a, unsigned c) { return a == &device && c == 7; }
static bool edp_read(struct edp_adapter *a, uint32_t off, uint32_t *out)
{
    assert(a == &device && off == 0x70040);
    *out = fault == 5 ? UINT32_MAX : 55;
    return true;
}
static bool peer_upper_held(struct edp_adapter *a, uint16_t command)
{
    return a == &device && command == 2 && fault != 6;
}
static bool peer_pair_matches(struct edp_adapter *a, uint32_t off, uint64_t expected)
{
    assert(a == &device && expected == PEER_ROUTE_FIRST);
    assert(off == PEER_UPPER_PTE + (accesses%2 ? 1483*8 : 0));
    return ++accesses != fault-6;
}
#define vmm_diagnostic_kernel_physical_unmapped(r,s,n,b,...) vmm_diagnostic_kernel_physical_unmapped(r,s,n,52,__VA_ARGS__)
#define vmm_diagnostic_readonly_register_aliases(r,s,n,b,...) vmm_diagnostic_readonly_register_aliases(r,s,n,52,__VA_ARGS__)
#define console_printf(...) ((void)0)
#define PEER_RENDER_PTE 0x880000u
static struct { bool selected; } peer_rcs;
#include "../kernel/src/drivers/intel_peer_bar.inc"

static void prepare(unsigned phase)
{
    const uint32_t slots[] = {0x41,0x43,0x44,0x45,0x46,0x60,0x64,0x6f,0x70,
        0x7f,0x130,0x42,0x48,0x68,0xc2,0xc7,0xc8,0xa,0x138,0xffd,0x808,0x809,
        0x80a,0x80b,0x100,0x71,0x72,0xffe,0xfff,0x880};
    memset(&peer_bar,0,sizeof peer_bar);
    peer_bar.passes = phase;
    device.mapped = phase ? 29 + peer_rcs.selected : 17;
    memset(t[3],0,4096);
    for (unsigned i=0; i<device.mapped; ++i) {
        device.mmio_pages[i] = slots[i]*4096;
        t[3][i] = (0xc0000000ull + device.mmio_pages[i]) | VMM_PAGE_NO_EXECUTE | 0x11;
    }
}
int main(void)
{
    for(unsigned i=0;i<260;i++){t[i]=aligned_alloc(4096,4096);assert(t[i]);}
    layout();
    for (unsigned i=1;i<6;++i) t[2][i]=0;
    peer_trial.ram.ranges=ram; peer_trial.ram.count=2;
    device.backing.common.cr3=root; device.read_only=true;
    peer_trial.switch_step=3; peer_trial.scanout.command=7; peer_trial.scanout_limit=3;
    peer_graphics.live.guard_stage=peer_graphics.live.cpu_guard.epoch=peer_graphics.guard_epoch=1;
    result.mmio_base=0xc0000000;
    for (unsigned phase=0; phase<2; ++phase) {
        prepare(phase);
        assert(peer_bar_check(&device,phase) && !peer_bar_check(&device,phase));
        for(unsigned i=0;i<6144;++i) {
            prepare(phase);
            t[3][55]=((i<4096 ? 0xc0000000ull : 0x8a800000ull) + i*4096ull) | 3;
            assert(!peer_bar_check(&device,phase));
        }
        for(unsigned i=0;i<device.mapped;++i) {
            prepare(phase); t[3][i]|=2;
            assert(!peer_bar_check(&device,phase));
            prepare(phase); t[3][i]=0;
            assert(!peer_bar_check(&device,phase));
            prepare(phase); t[3][55]=t[3][i];
            assert(!peer_bar_check(&device,phase));
        }
        prepare(phase);
        t[2][1]=0xc0800083ull;
        assert(!peer_bar_check(&device,phase));
        t[2][1]=0;
        prepare(phase);
        t[1][1]=0x80000083ull;
        assert(!peer_bar_check(&device,phase));
        t[1][1]=0;
        for(fault=1;fault<=5;++fault) {
            prepare(phase);
            assert(!peer_bar_check(&device,phase));
        }
        fault=0;
    }
    for(fault=6;fault<=12;++fault) {
        prepare(1); accesses=0;
        for(unsigned i=0;i<3;++i) if(!peer_bar_post(&device,2,i)) break;
        assert(peer_bar.reads<3);
    }
    fault=accesses=fences=0; prepare(0);
    assert(peer_bar_check(&device,0) && fences==1);
    for(unsigned i=0;i<3;++i) assert(peer_bar_post(&device,2,i));
    assert(accesses==6 && !peer_bar_post(&device,2,3));
    prepare(1);
    assert(peer_bar_check(&device,1) && fences==5);
    peer_bar_report();
    peer_rcs.selected=true;
    prepare(1);
    assert(peer_bar_check(&device,1));
    prepare(1);
    t[3][29]|=VMM_PAGE_WRITABLE;
    assert(!peer_bar_check(&device,1));
    prepare(1);
    t[3][55]=t[3][29];
    assert(!peer_bar_check(&device,1));
    for(unsigned i=0;i<260;++i)free(t[i]);
    puts("PASS Air BAR0 and table exclusion, 12288 injected aliases, 138 pin faults, 4 large aliases, ordered read guards");
}
