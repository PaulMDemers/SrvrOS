#include <assert.h>
#include <stdio.h>
#include "../kernel/diagnostics/pro121_pipeline.h"

enum fault {OK,NO_OWNER,FROZEN,RESET,NO_BLOCK,EARLY_L3,NO_WIDI,NO_PEER,NO_MEMORY,
    MEDIA_BUSY,NO_POLICY,BAD_FUSE,OLD_REQ,UNCERTAIN,STUCK,RESERVED,LOST_PLANE,
    LOST_HOLD,SHIFTED_SURFACE,LATE,POST_FAIL,RELEASE_FAIL,NO_REOPEN,
    BAD_START,BAD_CTL,NONEMPTY,OTHER_ENGINE,NO_PIN,SHORT_RING,BAD_BACKING,
    NO_FREEZE,MISSING_HOLD,PARTIAL_MASK,WRONG_EPOCH,WRONG_SERIAL,CHANGED_ENTRY,OLD_BASELINE,
    SWITCH_STATE,LOST_FREEZE,REPLACED_PIN,STALE,FOREIGN,OLD_EPOCH,RECYCLED,
    EXTRA_BIT,EARLY_MEMORY,PIPE_REGRESSION,MISSING_PIPE,MISSING_MEMORY,
    TIMEOUT,BACKWARDS,LATE_REGRESSION,PIN_ON_RETURN,STOPPED_CLOCK,LAST_POLL,NEW_HOLD,RETURN_HOLD,END};
struct simulation {
    enum fault fault;
    uint64_t time,ticket;
    unsigned writes,reads,selector,edges,busy,bank_mask,release;
    bool closed,peer,plane,enabled,ready;
    unsigned snapshots,samples,index,blocks;
};
static uint64_t clock_us(void *ctx) {
    struct simulation *s=ctx;
    if(s->fault==FROZEN)return 1;
    if(s->samples && (s->fault==MISSING_PIPE || s->fault==MISSING_MEMORY))return s->time;
    if(s->fault==STOPPED_CLOCK && s->edges>=3)return s->time;
    if(s->fault==LAST_POLL)return 1+(++s->time/8);
    return ++s->time;
}
static void pause_step(void *ctx){(void)clock_us(ctx);}
static bool held(void *ctx,uint64_t epoch,uint64_t ticket) {
    struct simulation *s=ctx;
    return epoch==7 && s->ticket==ticket && s->plane && s->fault!=NO_OWNER &&
        !(s->fault==LOST_HOLD && s->writes);
}
static bool block(void *ctx,uint64_t *ticket) {
    struct simulation *s=ctx;
    assert(++s->blocks==1 && s->snapshots>=2);
    if(s->fault==NO_BLOCK)return false;
    s->closed=true;
    *ticket=s->ticket=42;
    return true;
}
static bool peer(void *ctx,uint64_t ticket) {
    struct simulation *s=ctx;
    assert(ticket==42 && s->closed && !s->peer);
    return s->peer=s->fault!=NO_PEER;
}
static bool snapshot(void *ctx,struct p121_snapshot *p) {
    struct simulation *s=ctx;
    ++s->snapshots;
    *p=(struct p121_snapshot){.serial=9,.first=16111,.pages=16,.backing_first=16112,
        .backing_pages=16,.protected=true,
        .exclusion={.epoch=7,.serial=9,.root=4096,.firmware=11,.proxy=12,.peer=13,
                    .submission=14,.engines=P121_ALL}};
    struct p121_exclusion *x=&p->exclusion;
    uint64_t *holds[]={&x->root,&x->firmware,&x->proxy,&x->peer,&x->submission};
    for(unsigned i=0;i<INTEL_ENGINE_COUNT;i++)p->words[i][4]=1;
    uint32_t *b=p->words[4];
    bool change=(s->fault==CHANGED_ENTRY && s->snapshots>1) ||
        (s->fault==SWITCH_STATE && s->samples);
    if(s->enabled!=change){b[2]=0x03eef000;b[3]=0xf001;}
    switch(s->fault) {
    case BAD_START:b[2]+=4096;break;
    case BAD_CTL:b[3]^=1;break;
    case NONEMPTY:b[0]=8;break;
    case OTHER_ENGINE:p->words[1][3]=1;break;
    case NO_PIN:p->protected=false;break;
    case SHORT_RING:p->pages--;break;
    case BAD_BACKING:p->backing_first++;break;
    case NO_FREEZE:x->submission=0;break;
    case WRONG_EPOCH:x->epoch++;break;
    case WRONG_SERIAL:x->serial++;break;
    case PARTIAL_MASK:x->engines^=1u<<s->index;break;
    case MISSING_HOLD:*holds[s->index]=0;break;
    case NEW_HOLD:if(s->writes)*holds[s->index]+=4096;break;
    case RETURN_HOLD:if(s->release)*holds[s->index]+=4096;break;
    case LOST_FREEZE:if(s->samples)x->submission=0;break;
    case REPLACED_PIN:if(s->writes)p->serial++;break;
    case PIN_ON_RETURN:if(s->release)p->protected=false;break;
    default:break;
    }
    return true;
}
static bool progress(void *ctx,struct p121_progress *p) {
    struct simulation *s=ctx;
    *p=(struct p121_progress){.epoch=7,.generation=12};
    if(!s->closed) {
        assert(!s->blocks);
        if(s->fault==OLD_BASELINE)p->memory=p->pipeline=31;
        return true;
    }
    assert(s->ticket==42 && s->peer && s->edges>=3);
    unsigned n=++s->samples;
    p->ticket=s->ticket;
    ++p->generation;
    /* One engine per step, destination first and memory one step later. */
    p->pipeline=n>=5?31u:(1u<<n)-1;
    p->memory=n>=6?31u:(1u<<(n-1))-1;
    switch(s->fault) {
    case LAST_POLL:if(n<256)p->memory&=15;break;
    case NO_MEMORY:return false;
    case STALE:--p->generation;break;
    case FOREIGN:++p->ticket;break;
    case OLD_EPOCH:--p->epoch;break;
    case RECYCLED:if(n>1)++p->generation;break;
    case EXTRA_BIT:p->pipeline|=32;break;
    case EARLY_MEMORY:p->memory|=16;break;
    case PIPE_REGRESSION:if(n==2)p->pipeline=p->memory=0;break;
    case MISSING_PIPE:p->pipeline&=~(1u<<s->index); /* fall through */
    case MISSING_MEMORY:p->memory&=~(1u<<s->index);break;
    case TIMEOUT:s->time+=BDW_TRAFFIC_BLOCK_US;break;
    case BACKWARDS:s->time=1;break;
    case LATE_REGRESSION:if(s->writes)p->memory=15;break;
    default:break;
    }
    s->ready=p->pipeline==31 && p->memory==31;
    return true;
}
static bool select_bank(void *ctx,uint32_t from,uint32_t to) {
    struct simulation *s=ctx;
    assert(s->ready && s->selector==from && s->closed && s->peer);
    s->selector=to;
    return true;
}
static bool read_word(void *ctx,uint32_t reg,uint32_t *out) {
    struct simulation *s=ctx;
    ++s->reads;
    *out=0;
    switch(reg) {
    case 0x6001c:*out=0x09ff063f;break;
    case 0x70180:*out=0x98000400;break;
    case 0x70188:*out=10240;break;
    case 0x7019c:case 0x701a4:break;
    case 0x701ac:*out=s->fault==SHIFTED_SURFACE && s->writes?4096:0;break;
    case 0x40d0:case 0x8028:*out=s->closed?0:0x5f;break;
    case 0x8108:*out=s->fault==RESET?4:0;break;
    case 0x8000:case 0x8004:case 0x8008:case 0x800c:case 0x8010:*out=s->closed?32:16;break;
    case 0x8014:*out=s->closed && s->fault!=NO_WIDI?0:16;break;
    case 0x8038:
        if(s->closed) {
            s->edges++;
            *out=s->fault==EARLY_L3?s->edges==1:s->edges==3;
        }
        break;
    case 0x12870:case 0x12878:case 0x1c870:case 0x1c878:*out=s->fault==MEDIA_BUSY?0x10000:0;break;
    case 0x8040:*out=1;break;
    case 0x9120:*out=s->fault==BAD_FUSE?0:3u<<25;break;
    case 0x138064:*out=3;break;
    case 0xfdc:*out=s->selector;break;
    case 0xb11c:s->bank_mask|=1u<<((s->selector>>24)&7);
        *out=s->fault==NO_POLICY?16:0;break;
    case 0x101008:if(s->fault==POST_FAIL && s->writes==6)return false;break;
    default:
        for(unsigned i=0;i<5;i++)if(reg==intel_completion_tlb[i]) {
            if(s->fault==OLD_REQ && i==4)*out=1;
            if(s->writes==i+1) {
                if(s->fault==RESERVED)*out=2;
                else if(s->busy || s->fault==STUCK){*out=1;s->busy=0;}
            }
            return true;
        }
        assert(0);
    }
    return true;
}
static enum intel_gt_write issue(void *ctx,uint32_t reg,uint32_t value) {
    static const unsigned order[]={0x4260,0x4264,0x4270,0x4268,0x426c,0x101008};
    struct simulation *s=ctx;
    assert(s->closed && s->peer && s->ready && s->bank_mask==255 && s->selector==0x01000012);
    assert(s->writes<6 && reg==order[s->writes] && value==1 && !s->busy);
    s->writes++;
    s->busy=s->writes<=5;
    if(s->fault==LOST_PLANE)s->plane=false;
    if(s->fault==LATE)s->time+=10000;
    return s->fault==UNCERTAIN && s->writes==s->index+1?GT_WRITE_UNCERTAIN:GT_WRITE_DONE;
}
static bool release(void *ctx,uint64_t ticket) {
    struct simulation *s=ctx;
    assert(ticket==42 && s->writes==6 && s->release++==0);
    if(s->fault==RELEASE_FAIL)return false;
    s->ticket=0;s->closed=s->fault==NO_REOPEN;
    return true;
}
static void run(enum fault f,bool enabled,unsigned index) {
    struct simulation s={.fault=f,.plane=true,.selector=0x01000012,.enabled=enabled,.index=index};
    struct p121_model m={0};
    struct p121_model_io io={&s,clock_us,held,read_word,select_bank,block,peer,
        snapshot,progress,issue,release,pause_step};
    bool success=f==OK || f==LAST_POLL;
    assert(p121_model_run(&m,io,7)==success);
    if(success) {
        assert(m.state==P121_RETURNED && m.completed==31 && m.posted &&
            m.issued==6 && m.polls==3 && s.release==1 && !s.closed);
        assert(m.queue==(enabled?QUEUE_FIRMWARE:QUEUE_DISABLED) && m.serial==9 &&
            m.retirement_polls==(f==LAST_POLL?256u:6u) && m.progress.memory==31 && m.progress.pipeline==31);
    } else {
        bool refused=f<=RESET || (f>=BAD_START && f<=OLD_BASELINE);
        assert(m.state==(refused?P121_REFUSED:P121_RETAINED) && s.blocks==!refused);
        if(f==UNCERTAIN)assert(s.writes==index+1 && m.issued==index);
        else if((f>=STUCK && f<=LATE) || f==REPLACED_PIN || f==NEW_HOLD || f==LATE_REGRESSION)
            assert(s.writes==1);
        else if((f>=POST_FAIL && f<=NO_REOPEN) || f==PIN_ON_RETURN || f==RETURN_HOLD)assert(s.writes==6);
        else assert(!s.writes);
        assert(s.release==(f==RELEASE_FAIL || f==NO_REOPEN || f==PIN_ON_RETURN || f==RETURN_HOLD));
        if(f==MISSING_PIPE || f==MISSING_MEMORY)
            assert(m.retirement_polls==256 && s.samples==256 && !s.bank_mask);
    }
    unsigned old=s.reads;
    assert(!p121_model_run(&m,io,7) && s.reads==old);
}
int main(void) {
    struct simulation s={.plane=true};
    struct p121_model m={0};
    struct p121_model_io io={&s,clock_us,held,read_word,select_bank,block,peer,
        snapshot,progress,issue,release,pause_step};
    assert(intel_bdw_bcs_port_claim(&s) && !intel_bdw_bcs_port_seal());
    assert(!p121_model_run(&m,io,7) && m.state==P121_REFUSED && !s.blocks && !s.reads);
    assert(intel_bdw_bcs_port_release(&s) && intel_bdw_bcs_port_seal());
    unsigned cases=1;
    for(unsigned enabled=0;enabled<2;enabled++)for(enum fault f=OK;f<END;f++) {
        unsigned count=f==UNCERTAIN?6:(f==MISSING_PIPE || f==MISSING_MEMORY ||
            f==MISSING_HOLD || f==PARTIAL_MASK || f==NEW_HOLD || f==RETURN_HOLD)?5:1;
        for(unsigned i=0;i<count;i++) {
            run(f,enabled,i);
            ++cases;
        }
    }
    printf("Pro pipeline: %u synthetic cases, no native provider or mapping grant\n",cases);
}
