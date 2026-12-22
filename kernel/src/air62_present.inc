/* Repeatable interactive Air6,2 lease. Only the broker sees CPU staging.
 * The inherited aperture stays excluded until the journal is retired. */
#include <srvros/process.h>
#include <srvros/scheduler.h>
#include "drivers/air62_pointer.h"
#include <srvros/backlight.h>

static struct {
    struct hsw_wake_result *wake;
    const struct hsw_wake_io *io;
    void (*service)(void *);
    void *arg;
    bool started,active,failed,ended,exited,clean,servicing;
    uint64_t tiles,partial,checkpoints,damage,late,max_progress_us;
    uint32_t initial,first,last,worst,gap;
    uint64_t begin,elapsed;
    uint8_t dirty[TILE_PAGES];
} desk;

struct pointer_timing {
    uint64_t count,queue,compose,pack,checks,latch,oldest,peak,over33;
};
static struct pointer_timing motion_time[2];
static unsigned unmatched;
static struct air62_counts input_counts;

/* Associate the most recent motion with the next successful submission.
 * This measures software delivery to confirmed latch, not panel scanout.
 * A clipped cursor can leave an unmatched event until a later repaint. */
static void desk_time(struct air62_pointer p,uint64_t submit,uint64_t begin,uint64_t end) {
    if(!p.scan)return;
    if(p.oldest<desk.begin || p.oldest>p.newest || p.newest>p.scan || p.scan>submit || submit-p.scan>250000 ||
       begin<submit || end<begin || desk_arm_us<end || desk_latch_us<desk_arm_us) {
        unmatched++;
        return;
    }
    struct pointer_timing *t=&motion_time[p.drag];
    uint64_t age=desk_latch_us-p.newest;
    t->count++;
    t->queue+=p.scan-p.newest;
    t->compose+=submit-p.scan;
    t->pack+=end-begin;
    t->checks+=(begin-submit)+(desk_arm_us-end);
    t->latch+=desk_latch_us-desk_arm_us;
    t->oldest+=desk_latch_us-p.oldest;
    if(age>t->peak)t->peak=age;
    if(age>33333)t->over33++;
}

static bool desk_prepare(uint64_t pa,uint32_t w,uint32_t h) {
    return pa==APERTURE && w==1440 && h==900 && !desk.started;
}
static bool desk_ready(void){return broker_open && !desk.failed && !desk.ended;}
static bool desk_active(void){return desk.active;}
static bool desk_begin(void) {
    if(!desk_ready() || desk.started || !display_access_pinned(&trial.s->token))return false;
    for(unsigned i=0;i<TILE_PAGES;i++)desk.dirty[i]=3;
    (void)air62_pointer_take();
    air62_input_begin();
    desk.servicing=true;
    desk.started=desk.active=true;
    return true;
}
static void desk_damage(uint32_t x,uint32_t y,uint32_t w,uint32_t h) {
    if(!desk.active || !w || !h || x>=1440 || y>=900 || w>1440-x || h>900-y){
        desk.failed=true;return;
    }
    /* Each surface owes every change since its previous presentation. */
    for(unsigned row=y/8;row<=(y+h-1)/8;row++)
        for(unsigned col=x/128;col<=(x+w-1)/128;col++)desk.dirty[row*12+col]=3;
    desk.damage++;
}
static void desk_set_checkpoint(void (*fn)(void *),void *arg) {
    desk.service=fn;desk.arg=fn?arg:NULL;
}
static bool desk_checkpoint(void) {
    if(flip_arms!=flip_latches)return false;
    if(desk.service) {
        broker_callback=false;
        desk.service(desk.arg);
        broker_callback=true;
        desk.checkpoints++;
    }
    return ownership() && motion_pinned();
}

static bool desk_pack(const uint32_t *pixels,unsigned slot) {
    uint32_t *dst=pmm_phys_to_virt(rh_pa+slot*CHUNK);
    unsigned copied=0;
    for(unsigned i=0;i<TILE_PAGES;i++) {
        if(!(desk.dirty[i]&(1u<<slot)))continue;
        unsigned x=i%12*128,y=i/12*8;
        uint32_t *tile=dst+tile_index(x,y);
        for(unsigned row=0;row<8;row++) {
            for(unsigned col=0;col<128;col++)
                tile[row*128+col]=(y+row<900 && x+col<1440)?pixels[(y+row)*1440+x+col]:0;
        }
        tile_check[slot][i]=tile_digest(tile);
        flush_lines(tile,1024);
        desk.dirty[i]&=~(1u<<slot);
        copied++;
    }
    __asm__ volatile("mfence":::"memory");
    if(motion_draws<2 && copied!=TILE_PAGES)return false;
    desk.tiles+=copied;
    if(copied<TILE_PAGES)desk.partial++;
    return true;
}
/* The hardware counter and all per-flip checks stay absolute. Only the
 * trace storage wraps. Fold each verified transition into the receipt. */
static void desk_record_flip(unsigned n,bool restore) {
    uint32_t latch=flip_latch[n%FLIP_N],delay=latch-flip_first[n%FLIP_N];
    if(delay>1)desk.late++;
    if(delay>desk.worst)desk.worst=delay;
    if(restore)return;
    if(!n)desk.first=latch;
    else if(latch-desk.last>desk.gap)desk.gap=latch-desk.last;
    desk.last=latch;
}
static bool desk_progress(uint64_t elapsed,bool renew) {
    uint64_t previous=desk.wake->desktop_progress;
    if(elapsed<previous || elapsed-previous>HSW_DESKTOP_US)return false;
    if(elapsed-previous>desk.max_progress_us)desk.max_progress_us=elapsed-previous;
    if(renew)desk.wake->desktop_progress=elapsed;
    return true;
}
static bool desk_submit(const void *pixels,uint64_t pitch) {
    struct air62_pointer sample=air62_pointer_take();
    uint64_t submit=timer_monotonic_us();
    unsigned n=motion_draws;
    if(!pixels || pitch!=1440*4 || confirmed_count>=UINT32_MAX-2 || !desk.active || !desk_ready() ||
       !flip_check(desk.wake,desk.io,n) || !motion_guards())return false;
    uint64_t begin=timer_monotonic_us();
    if(!desk_pack(pixels,n&1))return false;
    uint64_t end=timer_monotonic_us();
    if(end<begin)return false;
    if(end-begin>slowest_draw)slowest_draw=end-begin;
    /* A service window can run USB input. Revalidate all state after it.
     * No yield is permitted from arm through confirmed latch. */
    if(!desk_checkpoint() || !flip_one(desk.wake,desk.io,n,false))return false;
    desk_time(sample,submit,begin,end);
    motion_draws++;
    if(!desk_checkpoint() || !flip_state(desk.wake,desk.io,expected_surface,confirmed_count))return false;
    desk_record_flip(n,false);
    return desk_progress(desk.io->now()-desk.begin,true);
}
static bool desk_frame(const void *pixels,uint64_t pitch) {
    broker_callback=true;
    bool ok=desk_submit(pixels,pitch);
    broker_callback=false;
    if(!ok)desk.failed=true;
    return ok;
}
static bool desk_end(void) {
    if(!desk_ready() || !desk.active)return false;
    broker_callback=true;
    input_counts=air62_input_end();
    desk.servicing=false;
    bool ok=motion_draws?flip_one(desk.wake,desk.io,motion_draws,true):flip_check(desk.wake,desk.io,0);
    broker_callback=false;
    if(!ok){desk.failed=true;return false;}
    if(motion_draws)desk_record_flip(motion_draws,true);
    desk.active=false;desk.ended=true;
    return true;
}
static int desk_brightness(unsigned percent) {
    if(!desk.active || !desk_ready() || !sessions.panel || broker_callback ||
       flip_arms!=flip_latches || !display_access_pinned(&trial.s->token))return -1;
    broker_callback=true;
    int level=-1;
    if(ownership() && flip_state(desk.wake,desk.io,expected_surface,flip_counts[flip_arms%(FLIP_N+1)]))
        level=backlight_air62_percent(&trial.s->token,percent);
    broker_callback=false;
    return level;
}
static const struct display_present_backend desk_backend={
    .brightness=desk_brightness,
    .prepare=desk_prepare,.available=desk_ready,.active=desk_active,.begin=desk_begin,
    .damage=desk_damage,.frame=desk_frame,.end=desk_end,.set_checkpoint=desk_set_checkpoint
};

/* Each lifetime accepts one kernel-launched root. Keep system services
 * separate from deskd and retire both under one shared deadline. */
static bool desk_retire(uint64_t token,uint64_t start) {
    if(!token)return true;
    do {
        struct process_lifetime_status state;
        if(!process_lifetime_drain(token) || !process_lifetime_status(token,&state) ||
           !state.revoked)return false;
        if(!state.members)return process_lifetime_release(token);
        scheduler_yield();
    } while(timer_monotonic_us()-start<2000000);
    return false;
}

static bool desk_launch(void) {
    unsigned status=1;
    uint64_t client=process_lifetime_create(),services=0;
    bool ready=client!=0;
    if(ready) {
        services=process_lifetime_create();
        int64_t pid=services?process_lifetime_spawn(services,"/init","--system"):-1;
        ready=pid>0 && process_set_reaper(pid) && process_wait_startup(pid,300);
    }
    const char *args=sessions.temporary?"--air62-reopen-ram":
        sessions.number>1?"--air62-reopen":"--air62-present";
    bool ok=ready && process_lifetime_run(client,"/fat/bin/deskd",args,&status) && !status;
    uint64_t start=timer_monotonic_us();
    bool client_ok=!client || process_lifetime_revoke(client);
    bool services_ok=!services || process_lifetime_revoke(services);
    if(client_ok)client_ok=desk_retire(client,start);
    if(services_ok)services_ok=desk_retire(services,start);
    if(!client_ok || !services_ok || timer_monotonic_us()-start>=2000000)desk.failed=true;
    return ok && !desk.failed;
}

#ifdef AIR62_MAP_TEST
static bool desk_client(void);
#else
static bool desk_client(void) {
    __asm__ volatile("sti":::"memory");
#ifdef SRVROS_AIR62_WIFI
    bool ok=sessions.number==1 ? air62_wifi_run(desk_launch) : desk_launch();
#else
    bool ok=desk_launch();
#endif
    __asm__ volatile("cli":::"memory");
    return ok;
}
#endif

static bool desk_run(struct hsw_wake_result *r,const struct hsw_wake_io *io) {
    struct display_access_token *token=&trial.s->token;
    if(!flip_check(r,io,0) || !display_access_pin(token))return false;
    desk.initial=flip_counts[0];
    desk.wake=r;desk.io=io;
    if(display_present_prepare_owned(framebuffer_request.response->framebuffers[0],&desk_backend,token)) {
        desk.begin=io->now();
        if(!hsw_wake_in_budget(r,desk.begin,0))return false;
        r->desktop_begin=desk.begin;
        broker_open=true;
        desk.exited=desk_client();
        if(desk.servicing){input_counts=air62_input_end();desk.servicing=false;}
        broker_open=false;
        desk.elapsed=io->now()-desk.begin;
        r->desktop_us=desk.elapsed;
        r->desktop_begin=0;
        if(!desk_progress(desk.elapsed,false))return false;
        if(desk.failed || desk.active || desk.service || desk.arg || broker_callback ||
           !vmm_diagnostic_sole_kernel_root(trial.s->root) || !display_present_unprepare_owned(token))return false;
    }
    desk.wake=NULL;desk.io=NULL;
    if(flip_arms!=flip_latches || expected_surface || !display_present_handoff_idle() ||
       !flip_state(r,io,0,flip_counts[flip_arms%(FLIP_N+1)]) || !display_access_unpin(token))return false;
    desk.clean=true;
    return true;
}
