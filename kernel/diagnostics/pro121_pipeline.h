/* Executable specification only. There is no Pro traffic-block provider.
 * Deliberately unavailable in freestanding images. Never supply native MMIO. */
#if !__STDC_HOSTED__
#error "Pro pipeline model requires a synthetic provider"
#endif
#include <srvros/intel_bdw_traffic.h>
#include <srvros/intel_bdw_bcs_port.h>
#include <srvros/intel_completion_audit.h>
#include <srvros/intel_ggtt_invalidate.h>

enum p121_result { P121_NEW, P121_REFUSED, P121_RETAINED, P121_RETURNED };
enum { P121_ALL=(1u<<INTEL_ENGINE_COUNT)-1, P121_LIMIT=256 };
enum p121_queue { QUEUE_UNKNOWN, QUEUE_DISABLED, QUEUE_FIRMWARE };
/* Independent continuous holds, never inferred from idle queues. A provider
 * must advance a generation on any lapse, even between observations. */
struct p121_exclusion {
    uint64_t epoch,serial,root,firmware,proxy,peer,submission;
    uint32_t engines;
};
struct p121_snapshot {
    uint64_t serial;
    uint32_t first,pages,backing_first,backing_pages;
    uint32_t words[INTEL_ENGINE_COUNT][6];
    bool protected;
    struct p121_exclusion exclusion;
};
/* Synthetic independent evidence. One new generation per block, with
 * cumulative engine masks. Idle register samples cannot supply it. */
struct p121_progress {
    uint64_t epoch,ticket,generation;
    uint32_t pipeline,memory;
};
struct p121_model_io {
    void *ctx;
    uint64_t (*now)(void *);
    /* Same exclusive epoch, original display and full fetch tail pinned,
     * firmware, peers, WiDi and submissions excluded. Validate the ticket
     * if nonzero. All callbacks are synchronous and bounded. */
    bool (*held)(void *,uint64_t epoch,uint64_t ticket);
    bool (*read)(void *,uint32_t reg,uint32_t *value);
    bool (*select)(void *,uint32_t expected,uint32_t target);
    bool (*block)(void *,uint64_t *ticket);
    bool (*peer_complete)(void *,uint64_t ticket);
    bool (*snapshot)(void *,struct p121_snapshot *);
    bool (*progress)(void *,struct p121_progress *);
    enum intel_gt_write (*request)(void *,uint32_t reg,uint32_t value);
    bool (*release)(void *,uint64_t ticket);
    void (*pause)(void *);
};
struct p121_model {
    const struct p121_model *self;
    struct p121_model_io io;
    enum p121_result state;
    uint64_t epoch,ticket,begin,last;
    enum p121_queue queue;
    uint64_t serial,baseline;
    struct p121_progress progress;
    struct p121_exclusion exclusion;
    unsigned retirement_polls;
    unsigned polls,attempts,issued,completed;
    bool posted;
};
/* Preserve the firmware interval even when BCS is disabled. The provider
 * must exclude submissions continuously, including during reopening. */
static bool model_queue(struct p121_model *m) {
    struct p121_snapshot s={0};
    if(!intel_bdw_bcs_port_sealed() || !m->io.snapshot(m->io.ctx,&s) || !s.serial || !s.protected ||
       s.first!=16111 || s.pages!=16 ||
       s.backing_first!=16112 || s.backing_pages!=16)return false;
    const struct p121_exclusion *x=&s.exclusion,*old=&m->exclusion;
    if(x->epoch!=m->epoch || x->serial!=s.serial || x->engines!=P121_ALL ||
       !x->root || (x->root&4095) || !x->firmware || !x->proxy || !x->peer ||
       !x->submission)return false;
    if(m->serial && (x->root!=old->root || x->firmware!=old->firmware ||
       x->proxy!=old->proxy || x->peer!=old->peer || x->submission!=old->submission))return false;
    enum p121_queue q=QUEUE_DISABLED;
    for(unsigned i=0;i<INTEL_ENGINE_COUNT;i++) {
        const uint32_t *v=s.words[i];
        if(v[0] || v[1] || v[4]!=1 || v[5])return false;
        if(!v[2] && !v[3])continue;
        if(i!=4 || v[2]!=0x03eef000 || v[3]!=0xf001)return false;
        q=QUEUE_FIRMWARE;
    }
    if(!m->serial) {
        m->exclusion=*x;
        m->serial=s.serial;
        m->queue=q;
    }
    return m->serial==s.serial && m->queue==q;
}
static bool model_guard(struct p121_model *m) {
    if(m->self!=m || !m->io.held(m->io.ctx,m->epoch,m->ticket) || !model_queue(m))return false;
    uint64_t t=m->io.now(m->io.ctx);
    if(!t || t<m->last || t-m->begin>=BDW_TRAFFIC_BLOCK_US)return false;
    m->last=t;
    return true;
}
static bool model_read(void *ctx,uint32_t reg,uint32_t *out) {
    struct p121_model *m=ctx;
    return model_guard(m) && m->io.read(m->io.ctx,reg,out) && *out!=UINT32_MAX &&
        (reg!=0x40d0 || !(*out&BDW_GAM_RESET_REASONS)) && model_guard(m);
}
static bool model_select(void *ctx,uint32_t from,uint32_t to) {
    struct p121_model *m=ctx;
    return m->ticket && !((from^to)&~(15u<<24)) && model_guard(m) &&
        m->io.select(m->io.ctx,from,to) && model_guard(m);
}
/* Captured Pro12,1 Pipe A. This complements the independent full
 * framebuffer/alias pin in held(), never substitutes for it. */
static bool model_display(struct p121_model *m) {
    static const uint32_t regs[]={0x6001c,0x70180,0x70188,0x7019c,0x701a4,0x701ac};
    static const uint32_t expected[]={0x09ff063f,0x98000400,10240,0,0,0};
    for(unsigned i=0;i<6;i++) {
        uint32_t v;
        if(!model_read(m,regs[i],&v) || v!=expected[i])return false;
    }
    return true;
}
static bool model_sample(struct p121_model *m) {
    struct p121_progress p={0},old=m->progress;
    if(!m->ticket || !model_display(m) || !intel_bdw_traffic_still_blocked(m,model_read) ||
       !m->io.progress(m->io.ctx,&p) || !model_guard(m) ||
       p.epoch!=m->epoch || p.ticket!=m->ticket || p.generation<=m->baseline ||
       (old.generation && old.generation!=p.generation) ||
       (p.pipeline & ~P121_ALL) || (p.memory & ~p.pipeline) ||
       (old.pipeline & ~p.pipeline) || (old.memory & ~p.memory))return false;
    m->progress=p;
    return true;
}
static bool model_retire(struct p121_model *m) {
    uint64_t start=m->last;
    while(m->retirement_polls<P121_LIMIT) {
        ++m->retirement_polls;
        if(!model_sample(m))return false;
        if(m->progress.memory==P121_ALL)return m->last>start;
        m->io.pause(m->io.ctx);
    }
    return false;
}
static bool model_proof(struct p121_model *m) {
    return model_sample(m) && m->progress.memory==P121_ALL;
}
static bool model_issue(struct p121_model *m,uint32_t reg) {
    if(!model_proof(m))return false;
    ++m->attempts;
    if(m->io.request(m->io.ctx,reg,1)!=GT_WRITE_DONE)return false;
    ++m->issued;
    return model_guard(m);
}
static bool model_invalidate(struct p121_model *m) {
    uint32_t v;
    for(unsigned i=0;i<INTEL_ENGINE_COUNT;i++)
        if(!model_proof(m) || !model_read(m,intel_completion_tlb[i],&v) || v)return false;
    if(!model_read(m,INTEL_GGTT_INVALIDATE_REGISTER,&v) || v)return false;
    for(unsigned i=0;i<INTEL_ENGINE_COUNT;i++) {
        uint32_t reg=intel_completion_tlb[i];
        if(!model_read(m,reg,&v) || v || !model_issue(m,reg))return false;
        for(unsigned poll=0;poll<P121_LIMIT;poll++) {
            if(!model_proof(m) || !model_read(m,reg,&v) || (v&~1u))return false;
            if(!v)break;
            m->io.pause(m->io.ctx);
        }
        if(v)return false;
        m->completed|=1u<<i;
    }
    /* A posting read orders the trigger. It is not a completion ACK. */
    if(m->completed!=P121_ALL || !model_issue(m,INTEL_GGTT_INVALIDATE_REGISTER) ||
       !model_read(m,INTEL_GGTT_INVALIDATE_REGISTER,&v) || v || !model_proof(m))return false;
    m->posted=true;
    return true;
}
static bool p121_model_run(struct p121_model *m,struct p121_model_io io,uint64_t epoch) {
    if(!m || m->self || m->state!=P121_NEW)return false;
    *m=(struct p121_model){.self=m,.io=io,.epoch=epoch,.state=P121_REFUSED};
    if(!epoch || !io.ctx || !io.now || !io.held || !io.read || !io.select || !io.block ||
       !io.peer_complete || !io.snapshot || !io.progress || !io.request || !io.release || !io.pause)return false;
    m->last=m->begin=io.now(io.ctx);
    struct bdw_traffic_sample s={.ctx=m,.read=model_read,.l3_after_engines=true};
    if(!m->begin || !model_display(m) || !intel_bdw_traffic_open(&s) || !model_guard(m) || m->last==m->begin)return false;
    struct p121_progress before={0};
    if(!io.progress(io.ctx,&before) || !model_guard(m) || before.epoch!=epoch ||
       before.ticket || before.pipeline || before.memory || before.generation==UINT64_MAX)return false;
    m->baseline=before.generation;
    /* From the first possible side effect, failure retains the transaction.
     * Never clear a foreign request or retry an uncertain store. */
    m->state=P121_RETAINED;
    if(!io.block(io.ctx,&m->ticket) || !m->ticket || !model_guard(m))return false;
    bool drained=false;
    for(unsigned n=0;n<P121_LIMIT;n++) {
        ++m->polls;
        if(!intel_bdw_traffic_poll(&s,&drained))return false;
        if(!s.peer_completed && s.l3_closed_low) {
            if(!io.peer_complete(io.ctx,m->ticket) || !model_guard(m) ||
               !intel_bdw_traffic_peer_completed(&s))return false;
            continue;
        }
        if(drained)break;
        io.pause(io.ctx);
    }
    uint32_t selector,restored;
    if(!drained || !s.peer_completed || !s.l3_ack || !model_retire(m) ||
       !model_read(m,0xfdc,&selector) || !intel_bdw_traffic_l3_policy(&s,model_select) ||
       !model_read(m,0xfdc,&restored) || selector!=restored ||
       !model_invalidate(m) || !model_guard(m) || !io.release(io.ctx,m->ticket))return false;
    m->ticket=0;
    for(unsigned n=0;n<P121_LIMIT;n++) {
        bool open;
        if(!bdw_traffic_reopened(&s,&open))return false;
        if(open && intel_bdw_traffic_open(&s) && model_display(m) && model_guard(m)) {
            m->state=P121_RETURNED;
            return true;
        }
        if(open)return false;
        io.pause(io.ctx);
    }
    return false;
}
