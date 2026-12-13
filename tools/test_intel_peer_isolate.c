/* Exercise the production nesting and cleanup decisions with injected
 * provider failures. Real page walks and VT-d are tested separately. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <srvros/air_mailbox_split.h>
#include <srvros/intel_peer_dma_control.h>

#define BACKING_VA AIR_SPLIT_BACKING
#define PEER_DMA_VA AIR_SPLIT_PEER
#define EDP_VA AIR_SPLIT_EDP
#define PEER_UPPER_PTE 0xffd000
#define PEER_VTD 0xfed91000
#define INTEL_VTD_DRAIN_UNIT 0xfed90000
enum { PEER_IDENTITY_ARENA_PAGES=16, PEER_IDENTITY_COMPLETE=13, PEER_FINAL_DISPLAY=9 };
enum { OK, FULL, REJECT, LOST_LOAN, ACTIVE, WRITER, ALIAS, UNCERTAIN, CLOSE, ROLLBACK, GUARD_LOST };
static unsigned fault, switches, closes;
static bool trial_mapping_fault, holes;
static struct edp_adapter {
    bool map_fault;
    unsigned mapped;
    struct { bool mapped; struct { uint64_t cr3; } common; } backing;
} edp_session;
static struct { bool retained, writer, alias; } edp_span_drain;
static struct {
    bool retained, preflight;
    unsigned stage, switch_step, identity_used;
    uint64_t identity_arena;
    struct intel_peer_dma_control remap;
    struct { struct vmm_alias_ram ranges[1]; unsigned count; } ram;
} peer_trial;
static struct {
    struct edp_live_census { unsigned guard_stage; } live;
    uint64_t guard_epoch;
    bool returned;
} peer_graphics;
static struct { struct air_split_report report; bool passed; } peer_split;
static void console_printf(const char *fmt, ...) { assert(fmt); }
static bool peer_identity_memory(void) { return true; }
static bool peer_remap_baseline_unchanged(void) { return true; }
static bool peer_fresh_loan_held(void) { return !holes || fault!=LOST_LOAN; }
static bool peer_alias(uint64_t p, bool w) { return p==PEER_VTD && w; }
static bool peer_graphics_admit(struct edp_adapter *a)
{
    assert(holes && a==&edp_session);
    if(fault==REJECT)return false;
    peer_graphics.live.guard_stage=1;
    peer_graphics.guard_epoch=fault==GUARD_LOST?0:1;
    return true;
}
static void peer_switch_identity(struct edp_adapter *a, struct intel_peer_dma_control_io io)
{
    assert(holes && a==&edp_session && io.ctx==a && peer_graphics.live.guard_stage==1);
    ++switches;
    peer_trial.remap.writes=1;
    peer_trial.remap.state=fault==ACTIVE?INTEL_PEER_DMA_ACTIVE:INTEL_PEER_DMA_RESTORED;
    peer_trial.switch_step=5;
    peer_trial.stage=PEER_IDENTITY_COMPLETE;
    edp_span_drain.writer=fault==WRITER;
    edp_span_drain.alias=fault==ALIAS;
    edp_span_drain.retained=fault==UNCERTAIN;
}
static bool peer_graphics_close(struct edp_adapter *a)
{
    assert(holes && a==&edp_session);
    ++closes;
    if(fault==CLOSE)return false;
    if(peer_graphics.live.guard_stage)peer_graphics.live.guard_stage=3;
    peer_graphics.returned=true;
    return true;
}
bool air_mailbox_split(struct air_split_report *r,uint64_t root,uint64_t table,
                       const struct vmm_alias_ram *ram,unsigned n,bool drain,
                       bool (*exercise)(void *),void *context)
{
    assert(drain && !root && ram==peer_trial.ram.ranges && !n && table==0x410000);
    holes=true;
    bool ok=exercise(context);
    r->retained=peer_graphics.live.guard_stage==1 || fault==ROLLBACK;
    holes=r->retained;
    return ok && !holes;
}
#include "../kernel/src/drivers/intel_peer_isolate.inc"
int main(void)
{
    for(fault=OK;fault<=GUARD_LOST;++fault) {
        memset(&peer_trial,0,sizeof peer_trial);
        memset(&peer_graphics,0,sizeof peer_graphics);
        memset(&peer_split,0,sizeof peer_split);
        memset(&edp_span_drain,0,sizeof edp_span_drain);
        switches=closes=0;
        holes=false;
        edp_session.mapped=17;
        peer_trial.identity_arena=0x401000;
        peer_trial.identity_used=fault==FULL?16:14;
        peer_isolate_run(&edp_session,(struct intel_peer_dma_control_io){.ctx=&edp_session});
        peer_isolate_report();
        assert(switches==(fault==OK || (fault>=ACTIVE && fault<=ROLLBACK)));
        assert(closes==(fault!=FULL && !(fault>=ACTIVE && fault<=UNCERTAIN)));
        assert(peer_trial.retained==(fault>=ACTIVE && fault<=ROLLBACK));
        assert(holes==peer_trial.retained && peer_split.passed==(fault==OK));
        assert((peer_trial.stage==PEER_IDENTITY_COMPLETE)==(fault==OK));
    }
    puts("PASS joint isolation admission, ordered restoration and uncertain-state retention");
}
