/* Pro12,1 cooperative EFI observer only. The imported interval is private,
 * never lent or released. An empty ring is not permission to reuse it. */
#include <srvros/scanout_space.h>
#include <srvros/intel_bdw_bcs_port.h>
enum { P121_RING_FIRST=16111, P121_RING_PAGES=16, P121_RING_END=16127,
       P121_RING_FENCE=8704*4096 };
_Static_assert(P121_RING_FIRST*4096==0x03eef000 &&
               P121_RING_FIRST+P121_RING_PAGES==P121_RING_END &&
               1+((0xf001>>12)&511)==P121_RING_PAGES,"Pro firmware ring");
static struct scanout_interval p121_ring;
static uint64_t p121_ring_serial;
static bool p121_ring_verified;
static const struct scanout_space_range p121_ring_range={P121_RING_FIRST,P121_RING_PAGES};

static bool p121_ring_held(void) {
    return intel_bdw_bcs_port_sealed() && p121_ring_serial && p121_ring.serial==p121_ring_serial &&
        p121_ring.firmware && !p121_ring.lender && !p121_ring.driver &&
        p121_ring.address_pages==65536 &&
        scanout_interval_boot_framebuffer_matches(0xc0000000,0xb0000000,0x10000000,P121_RING_FENCE) &&
        scanout_interval_held(&p121_ring,0xc0000000,0xb0000000,0x10000000,P121_RING_FENCE,p121_ring_range);
}
static bool p121_reserve_ring(void) {
    /* A failed interval import must never reopen the inherited port. */
    if(!intel_bdw_bcs_port_seal())return false;
    if(p121_ring_serial)return p121_ring_held();
    if(!scanout_interval_protect_boot_framebuffer(0xc0000000,0xb0000000,0x10000000,P121_RING_FENCE) ||
       !scanout_interval_import_firmware(&p121_ring,0xc0000000,0xb0000000,0x10000000,
                                         P121_RING_FENCE,p121_ring_range))return false;
    p121_ring_serial=p121_ring.serial;
    return p121_ring_held();
}

/* Four exact GGTT scans and the unique stolen run are checked by the
 * caller. Validate the ring's 16 entries in that snapshot, never its data. */
static bool p121_ring_backing(const uint64_t *pt,unsigned entries,uint64_t base,uint64_t end) {
    if(!pt || entries!=1048576 || !base || (base&4095) || end<=base ||
       end>0xb0000000 || end-base!=0x4000000 || !p121_ring_held())return false;
    for(unsigned i=P121_RING_FIRST;i<P121_RING_END;i++)
        if(pt[i]!=((base+4096ull*(i+1))|1))return false;
    return true;
}

#ifndef SRVROS_PRO121_HOME_SCAN
enum p121_entry { P121_BLOCKED, P121_DISABLED, P121_FIRMWARE };
static enum p121_entry p121_ring_state(const uint32_t *v) {
    if(v[0] || v[1] || v[4]!=1 || v[5])return P121_BLOCKED;
    if(!v[2] && !v[3])return P121_DISABLED;
    if(v[2]==P121_RING_FIRST*4096 && v[3]==0xf001)return P121_FIRMWARE;
    return P121_BLOCKED;
}

/* A post-release disposition, never a capability to program hardware. */
static enum p121_entry p121_initialize(const struct p121_wake *w) {
    const struct intel_completion_result *c=&w->completion;
    const struct intel_engine_census *e=&w->engines;
    const struct p121_readers *r=&w->readers;
    if(w->g->uncertain || w->packets!=2 || !p121_ring_verified || !p121_ring_held() || !w->released || w->lease.reason ||
       w->lease.pinned || w->lease.writes!=3 || w->maps!=P_COUNT || w->retired!=P_COUNT ||
       !w->guard_complete || !w->quiet_complete || w->bcs_count!=5 ||
       !w->observed || !e->complete || !e->stable || e->samples!=2 || e->pending ||
       !c->complete || !c->stable || c->samples!=2 || c->reason || c->pending ||
       c->flip_wait || c->tlb_pending || c->parser_idle!=3 ||
       r->samples!=2 || r->drift || r->changed || r->mismatch || r->primary!=1 ||
       r->cursor || r->sprite || r->tp[0] || r->tp[1] || r->sa[0] || r->sa[1])
        return P121_BLOCKED;
    enum p121_entry state=p121_ring_state(w->bcs[0].words);
    if(state==P121_BLOCKED || e->enabled!=(state==P121_FIRMWARE?16u:0u) ||
       c->enabled!=e->enabled)return P121_BLOCKED;
    for(unsigned i=1;i<5;i++)
        if(p121_ring_state(w->bcs[i].words)!=state)return P121_BLOCKED;
    for(unsigned n=0;n<2;n++)for(unsigned k=0;k<INTEL_ENGINE_COUNT;k++) {
        enum p121_entry expected=k==4?state:P121_DISABLED;
        if(p121_ring_state(e->words[n][k])!=expected ||
           p121_ring_state(c->words[n][k])!=expected)return P121_BLOCKED;
    }
    return state;
}
#endif
