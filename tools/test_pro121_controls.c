/* Drive the Pro callbacks on the real host GT lease and takeover core. */
#define main completion_fixture_main
#include "test_intel_completion_audit.c"
#undef main
#include <srvros/intel_takeover_preflight.h>
#include <inttypes.h>
#include <stdarg.h>

enum {P_ENGINE=3,P_RESET=11};
struct p121_wake {
    struct model gt;
    struct intel_gt_access lease;
    struct intel_completion_result completion;
    struct intel_takeover_result controls;
    struct {unsigned drift,samples;} readers;
    unsigned packets;
};
static struct p121_wake w;
static unsigned reads,point;
static bool p121_ring_verified=true;
static bool p121_ring_held(void){return !is(&w.gt,"ring") || reads!=point;}
static bool p121_held(void *ctx){return ctx==&w && guard(&w.gt);}
static bool p121_leaf(struct p121_wake *p,unsigned i){
    assert(p==&w && i==(reads%6==5?P_RESET:P_ENGINE+reads%6));
    return !is(&w.gt,"alias") || reads!=point;
}
static const unsigned regs[]={0x20d0,0x120d0,0x1a0d0,0x1c0d0,0x220d0,0x941c};
static uint64_t p121_pa(struct p121_wake *p,unsigned i){
    (void)p;
    return 0xc0000000ull+(regs[i==P_RESET?5:i-P_ENGINE]&~4095u)
        +(is(&w.gt,"address") && reads==point?4096:0);
}
static uint32_t p121_load(unsigned page,unsigned reg){
    assert(reads<12 && reg==regs[reads%6] && p121_leaf(&w,page));
    assert(!intel_gt_access_close(&w.lease) && w.gt.writes==2);
    unsigned i=reads++;
    if(is(&w.gt,"epoch") && i==point)w.lease.engine_epoch++;
    if(is(&w.gt,"float-word") && i==point)return UINT32_MAX;
    if(is(&w.gt,"drift") && i==point)return 1;
    if(is(&w.gt,"busy") && i%6==point)return 3;
    if(is(&w.gt,"reserved") && i%6==point)return 32;
    return i%6==5?0:0xffff0000u;
}
/* The kernel console uses uint64_t for each %u. */
static void console_printf(const char *s,...){
    va_list ap;va_start(ap,s);
    for(;*s;s++)if(*s=='%'){assert(*++s=='u');printf("%" PRIu64,va_arg(ap,uint64_t));}
    else putchar(*s);
    va_end(ap);
}
#include "../kernel/src/drivers/pro121_controls.inc"

static bool pro_batch(void *ctx,uint32_t words[5][8],uint32_t c[6]){
    if(!batch_sample(ctx,words,c))return false;
    if(is(ctx,"enabled")){words[4][2]=0x03eef000;words[4][3]=0xf001;}
    return true;
}
int main(int argc,char **argv){
    assert(argc==3 && sscanf(argv[2],"%u",&point)==1);
    const char *mode=argv[1];
    w.gt=(struct model){.t=200000,.mode=mode};
    struct display_access_token token;
    assert(display_access_acquire(18,&token));
    assert(intel_gt_access_open(&w.lease,&token,7,(struct intel_gt_io){
        &w.gt,guard,read_gt,write_gt,now,pause_gt,NULL}));
    batch_parent=&w.lease;
    assert(intel_completion_observe(&w.completion,&w.lease,(struct intel_completion_io){
        &w.gt,obs_guard,group,context,obs_now,pro_batch}));
    w.readers.samples=w.packets=2;
    if(is(&w.gt,"stale"))w.lease.engine_epoch++;
    if(is(&w.gt,"unbatched"))w.completion.batches=0;
    if(is(&w.gt,"old-census")){w.completion.begin_us-=100001;w.completion.end_us-=100001;}
    if(is(&w.gt,"expired"))w.gt.t+=100001;
    if(is(&w.gt,"queue-change"))w.readers.drift=16;
    struct intel_takeover_result *r=&w.controls;
    bool ok=p121_controls_observe(&w);
    assert(!p121_controls_observe(&w) && w.gt.writes==2);
    if(is(&w.gt,"expired")){
        assert(!ok && !reads && !intel_gt_access_close(&w.lease) && w.lease.pinned);
        assert((w.lease.reason&GT_ACCESS_CLOCK) && !display_access_allowed());
        return 0;
    }
    if(is(&w.gt,"epoch")){
        assert(!ok && reads==point+1 && r->borrow.active && !intel_gt_access_close(&w.lease));
        assert(!display_access_allowed() && w.lease.pinned);
        return 0;
    }
    if(is(&w.gt,"ring") || is(&w.gt,"alias") || is(&w.gt,"address"))
        assert(!ok && reads==point);
    else if(is(&w.gt,"float-word"))assert(!ok && reads==point+1 && (r->reason&INTEL_TAKEOVER_FLOAT));
    else if(is(&w.gt,"drift"))assert(!ok && reads==12 && r->reason==INTEL_TAKEOVER_CHANGED);
    else if(is(&w.gt,"stale") || is(&w.gt,"unbatched") || is(&w.gt,"old-census") || is(&w.gt,"queue-change"))
        assert(!ok && !reads);
    else {
        assert(ok && r->complete && reads==12 && r->returned && r->blocked);
        assert(r->quiescent==is(&w.gt,"normal"));
        assert(r->geometry==(is(&w.gt,"enabled")?15u:31u));
    }
    assert(reads==r->reads && !r->borrow.active);
    assert(intel_gt_access_close(&w.lease) && w.gt.writes==3 && display_access_release(&token,true));
    p121_controls_report(&w);
}
