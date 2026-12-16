#include <assert.h>
#include <stdio.h>
#include "../kernel/diagnostics/pro121_pipeline.h"

enum fault {OK,NO_OWNER,FROZEN,RESET,NO_BLOCK,EARLY_L3,NO_WIDI,NO_PEER,NO_MEMORY,
    MEDIA_BUSY,NO_POLICY,BAD_FUSE,OLD_REQ,UNCERTAIN,STUCK,RESERVED,LOST_PLANE,
    LOST_HOLD,SHIFTED_SURFACE,LATE,POST_FAIL,RELEASE_FAIL,NO_REOPEN,END};
struct simulation {
    enum fault fault;
    uint64_t time,ticket;
    unsigned writes,reads,selector,edges,busy,bank_mask,release;
    bool closed,peer,plane;
};
static uint64_t clock_us(void *ctx) {
    struct simulation *s=ctx;
    return s->fault==FROZEN?1:++s->time;
}
static void pause_step(void *ctx){(void)clock_us(ctx);}
static bool held(void *ctx,uint64_t epoch,uint64_t ticket) {
    struct simulation *s=ctx;
    return epoch==7 && s->ticket==ticket && s->plane && s->fault!=NO_OWNER &&
        !(s->fault==LOST_HOLD && s->writes);
}
static bool block(void *ctx,uint64_t *ticket) {
    struct simulation *s=ctx;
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
static bool memory(void *ctx,uint64_t ticket) {
    struct simulation *s=ctx;
    assert(ticket==42 && s->closed && s->peer && s->edges>=3);
    return s->fault!=NO_MEMORY;
}
static bool select_bank(void *ctx,uint32_t from,uint32_t to) {
    struct simulation *s=ctx;
    assert(s->selector==from && s->closed && s->peer);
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
    assert(s->closed && s->peer && s->bank_mask==255 && s->selector==0x01000012);
    assert(s->writes<6 && reg==order[s->writes] && value==1 && !s->busy);
    s->writes++;
    s->busy=s->writes<=5;
    if(s->fault==LOST_PLANE)s->plane=false;
    if(s->fault==LATE)s->time+=10000;
    return s->fault==UNCERTAIN?GT_WRITE_UNCERTAIN:GT_WRITE_DONE;
}
static bool release(void *ctx,uint64_t ticket) {
    struct simulation *s=ctx;
    assert(ticket==42 && s->writes==6 && s->release++==0);
    if(s->fault==RELEASE_FAIL)return false;
    s->ticket=0;s->closed=s->fault==NO_REOPEN;
    return true;
}
int main(void) {
    for(enum fault f=OK;f<END;f++) {
        struct simulation s={.fault=f,.plane=true,.selector=0x01000012};
        struct p121_model m={0};
        struct p121_model_io io={&s,clock_us,held,read_word,select_bank,block,peer,memory,issue,release,pause_step};
        assert(p121_model_run(&m,io,7)==(f==OK));
        if(f==OK)assert(m.state==P121_RETURNED && m.completed==31 && m.posted &&
            m.issued==6 && m.polls==3 && s.release==1 && !s.closed);
        else {
            assert(m.state==(f<=RESET?P121_REFUSED:P121_RETAINED));
            if(f<=OLD_REQ)assert(!s.writes);
            if(f>=UNCERTAIN && f<=LATE)assert(s.writes==1);
            if(f<RELEASE_FAIL)assert(!s.release);
        }
        unsigned old=s.reads;
        assert(!p121_model_run(&m,io,7) && s.reads==old);
    }
    printf("Pro pipeline: %u synthetic cases, no native provider or mapping grant\n",END);
}
