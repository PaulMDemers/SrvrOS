#include <srvros/intel_bdw_surface.h>
/* Fixed-mode Broadwell backend. The original surface is a third, read-only
 * recovery target. The two private slots keep their translations for the
 * whole presentation session. Only a completed retirement changes front. */
#include <srvros/display_present.h>
#if defined(SRVROS_AIR71_INPUT) || defined(SRVROS_AIR72_INPUT)
#include "air62_input.h"
static struct air62_counts desk_input;
#endif
#include <srvros/display_access.h>
#include <srvros/service_window.h>
#include <srvros/intel_bdw_primary_flip.h>
#include <srvros/intel_bdw_private_frame.h>

#ifdef SRVROS_AIR71_SCANOUT
#define DESK_PANEL BDW_PANEL_AIR71
enum { DESK_WIDTH=1366, DESK_HEIGHT=768, DESK_PAGES=BDW_AIR71_PRIVATE_PAGES };
#define DESK_CONTROL 0x98000400u
#else
#define DESK_PANEL BDW_PANEL_AIR72
enum { DESK_WIDTH=1440, DESK_HEIGHT=900, DESK_PAGES=BDW_PRIVATE_PAGES };
#define DESK_CONTROL 0xd8000400u
#endif
#define DESK_SOURCE (((DESK_WIDTH-1u)<<16)|(DESK_HEIGHT-1u))
enum { DESK_COLS=(DESK_WIDTH+127)/128, DESK_ROWS=(DESK_HEIGHT+7)/8,
       DESK_STRIDE=DESK_COLS*512, DESK_TILES=DESK_COLS*DESK_ROWS,
       DESK_ORIGINAL=2, DESK_BYTES=DESK_PAGES*4096 };
_Static_assert(DESK_TILES+128==DESK_PAGES,"Broadwell fetch tail");
static const uint32_t desk_gpu[]={0x10200000,0x10800000,0};
/* Session-local request numbers include unchanged submissions. This lets
 * deskd correlate a late loop with a specific hardware latch, even after a
 * no-op. Record exceptions only, without console or storage I/O on the path. */
enum { DESK_TRACE_LIMIT=128 };
struct desk_gap {
    uint64_t request,previous,start,arm,latch,tiles,checkpoint_max;
    uint32_t delta;
};
static struct {
    struct display_access_token token;
    uint64_t root, physical[2], sequence, frames, retired, sessions, tiles, stores, invalidations;
    uint64_t fast, slow, acknowledgements, mask_writes, last_latch, gap_us, gaps, wait_us;
    uint32_t mask, enable, previous_frame;
    uint64_t single, double_refresh;
    uint64_t frame_start, early_frames, early_single, early_us, prep_us, prep_max;
    /* Per session, unlike the cumulative ownership counters. */
    uint64_t streak, streak_us, longest, longest_us;
    uint64_t requests, exceptions, noops, arm_time, tiles_before, checkpoint_max;
    struct desk_gap trace[DESK_TRACE_LIMIT];
    bool events, previous_rotation;
    unsigned fallback,claim_yields;
    uint32_t *image[2];
    struct bdw_damage damage;
    unsigned front,target;
#ifdef SRVROS_AIR72_DIM
    unsigned saved_front;
    bool parked,reset_plane;
#endif
    bool prepared,active,bound,fault,changed;
    void (*checkpoint)(void *);
    void *arg;
    struct bdw_flip_source source;
    struct intel_bdw_primary_flip flip;
} desk;

/* Platform operations run in the kernel address space on the display CPU. */
static uint32_t desk_control(void) {
#ifdef SRVROS_AIR72_S3_HOME
    if (desk.reset_plane) return DESK_CONTROL & ~(1u<<30);
#endif
    return DESK_CONTROL;
}
static bool desk_guard(void);
static bool desk_readers(void);
static bool desk_vector(bool bound);
static bool desk_bind(bool publish);
static uint32_t desk_load(uint32_t);
static enum intel_gt_write desk_arm(uint32_t);
static uint64_t desk_clock(void);
static bool desk_wait(void);
static void desk_flush(uint32_t *);
static void desk_fence(void);

/* An interrupted console presenter can still hold a shared reference
 * after its last paint. Drop the I/O gate and restore interrupts before
 * giving it CPU time. No token, pin or MMIO operation spans this wait.
 * Exclusive owners and busy presentation sessions are never displaced. */
static bool desk_claim_display(struct service_window *window,const bool *ready)
{
    uint64_t start=desk_clock();
    desk.claim_yields=0;
    while (*ready && display_present_handoff_idle()) {
        if (display_access_acquire(0x4149524445534bull,&desk.token)) return true;
        if (!display_access_allowed() || !window->held || !(window->flags&512) ||
            desk.claim_yields>=64 || desk_clock()-start>=100000) return false;
        service_window_end(*window);
        if (scheduler_io_active()) {
            *window=service_window_begin();
            return false;
        }
        ++desk.claim_yields;
        scheduler_yield();
        *window=service_window_begin();
    }
    return false;
}

/* Broadwell PRM 2c pp. 354–355, 1255. Poll the sticky primary
 * completion event with CPU delivery disabled. Do not consume inherited
 * events or change IER, the master switch or any other interrupt source. */
enum { DESK_IMR=0x44404, DESK_IIR=0x44408, DESK_IER=0x4440c, DESK_DONE=1u<<4 };
static bool desk_event_alias(void);
static void desk_event_post(uint32_t reg,uint32_t value);

static bool desk_event_store(uint32_t reg,uint32_t value)
{
    if (!desk_guard() || !desk_readers() || !desk_event_alias() ||
        (desk.enable&DESK_DONE) || desk_load(DESK_IER)!=desk.enable) return false;
    uint32_t mask=desk.events ? desk.mask&~DESK_DONE : desk.mask;
    if (desk_load(DESK_IMR)!=mask) return false;
    if (reg==DESK_IMR) {
        if (value!=(mask^DESK_DONE) || (desk_load(DESK_IIR)&DESK_DONE)) return false;
    } else if (reg!=DESK_IIR || !desk.events || value!=DESK_DONE ||
               !(desk_load(DESK_IIR)&DESK_DONE)) return false;
    desk_event_post(reg,value);
    return reg==DESK_IMR ? desk_load(reg)==value : !(desk_load(reg)&DESK_DONE);
}

static bool desk_fail(void)
{
    /* Includes ambiguous stores and timeouts. Never retry an arm, unmap,
     * or reopen the console over an unknown live surface. */
#if defined(SRVROS_AIR71_INPUT) || defined(SRVROS_AIR72_INPUT)
    desk_input=air62_input_end();
#endif
    desk.fault=true;
    return false;
}

static bool desk_live(unsigned slot)
{
    return slot<=DESK_ORIGINAL && !desk.fault && desk_guard() && desk_readers() &&
        desk_load(0x70180)==desk_control() && desk_load(0x70188)==DESK_STRIDE &&
        desk_load(0x6001c)==DESK_SOURCE && !desk_load(0x701a4) &&
        (desk_load(0x7019c)&~8u)==desk_gpu[slot] &&
        desk_load(0x701ac)==desk_gpu[slot];
}

static bool desk_event_control(uint32_t mask)
{
    return desk_guard() && desk_event_alias() && !(desk.enable&DESK_DONE) &&
        desk_load(DESK_IER)==desk.enable && desk_load(DESK_IMR)==mask;
}

static bool desk_event_idle(void)
{
    return !desk.events || (desk_event_control(desk.mask&~DESK_DONE) &&
        !(desk_load(DESK_IIR)&DESK_DONE));
}

/* Include late submissions too. Never bridge entry, an idle gap, a
 * skipped hardware refresh, or a session boundary. Frame IDs wrap. */
static void desk_count_run(uint32_t latch,uint64_t at)
{
    if (!desk.previous_rotation || at<=desk.last_latch ||
        at-desk.last_latch>100000 || (uint32_t)(latch-desk.previous_frame)!=1) {
        desk.streak=desk.streak_us=0;
        return;
    }
    ++desk.streak;
    desk.streak_us+=at-desk.last_latch;
    if (desk.streak>desk.longest) {
        desk.longest=desk.streak;
        desk.longest_us=desk.streak_us;
    }
}

static bool desk_event_start(bool new_session)
{
    if (desk.events || !desk_live(DESK_ORIGINAL) || !desk_event_alias()) return false;
    desk.last_latch=0;
    desk.streak=desk.streak_us=0;
    if (new_session) {
        desk.requests=desk.exceptions=desk.noops=0;
        desk.longest=desk.longest_us=0;
    }
    desk.previous_rotation=false;
    desk.mask=desk_load(DESK_IMR);
    desk.enable=desk_load(DESK_IER);
    if ((desk.enable&DESK_DONE) || !(desk.mask&DESK_DONE) || (desk_load(DESK_IIR)&DESK_DONE)) {
        desk.fallback=1;
        return true;
    }
    if (!desk_event_control(desk.mask) || !desk_event_store(DESK_IMR,desk.mask&~DESK_DONE)) return false;
    ++desk.mask_writes;
    desk.events=true;
    return desk_event_idle();
}

static bool desk_event_stop(void)
{
    if (!desk.events) return true;
    if (!desk_event_idle() || !desk_event_store(DESK_IMR,desk.mask) ||
        !desk_event_control(desk.mask) || (desk_load(DESK_IIR)&DESK_DONE)) return false;
    ++desk.mask_writes;
    desk.events=false;
    return true;
}

static bool desk_pending(void)
{
    return desk.active && desk.bound && !desk.fault && desk.front!=desk.target &&
        desk.front<=DESK_ORIGINAL && desk.target<=DESK_ORIGINAL && desk_guard();
}

static uint64_t desk_now(void *ctx) { return ctx==&desk ? desk_clock() : 0; }

static bool desk_proof(void *ctx,const struct bdw_flip_source *s,struct bdw_flip_proof *p)
{
    if (ctx!=&desk || s!=&desk.source || !desk_pending() ||
        s->binding.sequence!=desk.sequence || s->binding.from_gpu!=desk_gpu[desk.front] ||
        s->binding.to_gpu!=desk_gpu[desk.target]) return false;
    *p=(struct bdw_flip_proof){s,&desk,&desk,&desk.token,&desk_gpu[desk.front],
        &desk_gpu[desk.target],desk.root,desk.token.epoch,desk.sequence,desk_clock(),
        BDW_FLIP_REQUIRED,desk.flip.p.state};
    return true;
}

static bool desk_read(void *ctx,uint32_t reg,uint32_t *v)
{
    if (ctx!=&desk || !desk_pending()) return false;
    switch (reg) {
    case 0x6001c: case 0x70040: case 0x70180: case 0x70188:
    case 0x7019c: case 0x701a4: case 0x701ac: *v=desk_load(reg);return true;
    default: return false;
    }
}

static enum intel_gt_write desk_write(void *ctx,uint32_t reg,uint32_t value)
{
    if (ctx!=&desk || reg!=0x7019c || !desk_pending() || value!=desk_gpu[desk.target] ||
        !desk_live(desk.front) || !desk_event_idle()) return GT_WRITE_NONE;
    desk.arm_time=desk_clock();
    return desk_arm(value);
}

static bool desk_pause(void)
{
    if (desk.checkpoint) {
        uint64_t before=desk_clock();
        desk.checkpoint(desk.arg);
        uint64_t after=desk_clock();
        if (after>=before && after-before>desk.checkpoint_max)
            desk.checkpoint_max=after-before;
    }
    return desk_pending() && desk_readers() && desk_wait();
}

static void desk_record_gap(uint32_t delta,uint64_t at)
{
    uint64_t i=desk.exceptions++;
    if (i<DESK_TRACE_LIMIT)
        desk.trace[i]=(struct desk_gap){desk.requests,desk.last_latch,desk.frame_start,
            at ? desk.arm_time : 0,at,desk.tiles-desk.tiles_before,desk.checkpoint_max,delta};
}

/* Every arm starts with the sticky bit clear. Observe its new event only
 * after the live register and frame checks. Recheck the latched surface
 * after acknowledging it. Keep the original two-refresh hold on entry,
 * on exit (before any translation changes), and when polling is unavailable. */
static bool desk_retire(unsigned target)
{
    uint32_t latch=desk.flip.p.after_frame;
    uint64_t at=desk.flip.p.last;
    bool rotation=target!=DESK_ORIGINAL && desk.front!=DESK_ORIGINAL;
    for (unsigned n=0;n<BDW_FLIP_POLLS;n++) {
        if (!desk_pending() || !desk_live(target)) return false;
        bool held=(uint32_t)(desk.flip.p.before_frame-latch)>=2 &&
                  (uint32_t)(desk.flip.p.before_frame-latch)<=8;
        if (!held && (!rotation || !desk.events)) goto wait;
        bool done=false;
        if (desk.events) {
            if (!desk_event_control(desk.mask&~DESK_DONE)) return false;
            done=!!(desk_load(DESK_IIR)&DESK_DONE);
            if (!done && !held) goto wait;
            if (done) {
                if (!desk_event_store(DESK_IIR,DESK_DONE) || !desk_event_idle()) return false;
                ++desk.acknowledgements;
            } else {
                /* A missing event can only downgrade after the full hold. */
                if (!desk_event_stop()) return false;
                desk.fallback=2;
            }
        }
        if (!intel_bdw_primary_flip_recheck(&desk.flip) || !desk_live(target) ||
            !desk_event_idle()) return false;
        if (!held && done) ++desk.fast;
        else ++desk.slow;
        if (target!=DESK_ORIGINAL) {
            desk_count_run(latch,at);
            uint32_t advance=latch-desk.previous_frame;
            /* The panel can latch on time while the caller is descheduled.
             * Preserve that distinction in the same request trace. */
            if (desk.last_latch && (advance!=1 || (at>desk.last_latch && at-desk.last_latch>25000)
                    || desk.checkpoint_max>8000)) desk_record_gap(advance,at);
            /* Separate frames already submitted in the first half of a
             * refresh from idle/input gaps. Count every miss in that set,
             * even when the next latch took more than 100 ms. */
            if (desk.previous_rotation && desk.frame_start>=desk.last_latch &&
                desk.frame_start-desk.last_latch<=8333 && at>desk.last_latch) {
                ++desk.early_frames;
                desk.early_us+=at-desk.last_latch;
                if ((uint32_t)(latch-desk.previous_frame)==1) ++desk.early_single;
                uint64_t prep=desk.flip.p.begin-desk.frame_start;
                desk.prep_us+=prep;
                if (prep>desk.prep_max) desk.prep_max=prep;
            }
            if (desk.last_latch && at>desk.last_latch && at-desk.last_latch<=100000) {
                ++desk.gaps;
                desk.gap_us+=at-desk.last_latch;
                uint32_t delta=latch-desk.previous_frame;
                if (delta==1) ++desk.single;
                if (delta==2) ++desk.double_refresh;
            }
            desk.previous_rotation=rotation;
            desk.last_latch=at;
            desk.previous_frame=latch;
            desk.wait_us+=desk.flip.p.last-desk.flip.p.begin;
        }
        desk.front=target;
        ++desk.retired;
        return true;
wait:
        if (!desk_pause() || !intel_bdw_primary_flip_recheck(&desk.flip)) return false;
    }
    return false;
}

static bool desk_switch(unsigned target)
{
    if (target>DESK_ORIGINAL || target==desk.front || desk.sequence==UINT64_MAX ||
        !desk_vector(true) || !desk_live(desk.front)) return false;
    desk.target=target;
    /* No outstanding callback survives a completed retirement. Each
     * transaction uses a fresh sequence and a single-use source. */
    desk.flip=(struct intel_bdw_primary_flip){0};
    desk.source=(struct bdw_flip_source){.object=&desk.source,.binding={
        .owner=&desk,.provider=&desk,.lifetime=&desk.token,
        .from_mapping=&desk_gpu[desk.front],.to_mapping=&desk_gpu[target],
        .root=desk.root,.epoch=desk.token.epoch,.sequence=++desk.sequence,
        .admitted_at=desk_clock(),.ggtt_address_bytes=0x100000000ull,
        .from_gpu=desk_gpu[desk.front],.to_gpu=desk_gpu[target],.mapped_bytes=DESK_BYTES,
        .vendor=0x8086,.device=0x1626,.source_size=DESK_SOURCE,.control=desk_control(),.stride=DESK_STRIDE}};
    struct bdw_flip_io io={&desk,desk_proof,desk_read,desk_write,desk_now};
    if (!intel_bdw_primary_flip_begin(&desk.flip,&desk.source,io)) return false;
    for (unsigned i=0;i<BDW_FLIP_POLLS;i++) {
        if (!desk_pause()) return false;
#if defined(SRVROS_AIR71_INPUT) || defined(SRVROS_AIR72_INPUT)
        /* One bounded FIFO inspection per millisecond of ordinary rotation.
         * Never service USB during the initial flip or firmware handback. */
        if (target!=DESK_ORIGINAL && desk.front!=DESK_ORIGINAL && i<32 && !(i&1) &&
            desk_pending()) air62_input_poll(AIR62_WAIT);
#endif
        enum bdw_flip_status status=intel_bdw_primary_flip_poll(&desk.flip);
        if (status==BDW_FLIP_WAIT) continue;
        if (status!=BDW_FLIP_DONE) return false;
        return desk_retire(target);
    }
    return false;
}

static bool desk_prepare(uint64_t physical,uint32_t width,uint32_t height)
{
    struct bdw_surface_plan p=bdw_surface_plan(DESK_PANEL);
    if (width!=p.width || height!=p.height || p.columns*512!=DESK_STRIDE ||
        p.pages!=DESK_PAGES || p.bands!=1) return false;
    if (desk.prepared || desk.fault || physical!=0xb0000000 || width!=DESK_WIDTH || height!=DESK_HEIGHT ||
        !desk.image[0] || !desk.image[1] || desk.image[0]==desk.image[1] ||
        !desk_live(DESK_ORIGINAL) || !desk_vector(false)) return false;
    desk.front=DESK_ORIGINAL;
    desk.prepared=true;
    return true;
}
static bool desk_available(void) { return desk.prepared && !desk.fault; }
static bool desk_active(void) { return desk_available() && desk.active; }
static void desk_checkpoint(void (*fn)(void *),void *arg) { desk.checkpoint=fn;desk.arg=arg; }

static void desk_damage(uint32_t x,uint32_t y,uint32_t w,uint32_t h)
{
    if (desk_active() && bdw_damage_add(&desk.damage,DESK_PANEL,x,y,w,h)) desk.changed=true;
}

static bool desk_row_held(void)
{
    if (desk.checkpoint) desk.checkpoint(desk.arg);
    return desk_live(desk.front);
}

static enum intel_gt_write desk_exchange(unsigned slot,unsigned i,uint64_t old,uint64_t next);
static bool desk_invalidate(void);

static uint64_t desk_entry(unsigned slot,unsigned i,bool bound)
{
    return bound ? (desk.physical[slot]+4096ull*i)|1 : NATIVE_DUMMY;
}
static bool desk_bind(bool publish)
{
    if (publish==desk.bound || !desk_vector(!publish) || !desk_live(DESK_ORIGINAL)) return false;
    for (unsigned b=0;b<2;b++) for (unsigned i=0;i<DESK_PAGES;i++) {
        if (!(i%32) && !desk_live(DESK_ORIGINAL)) return false;
        if (desk_exchange(b,i,desk_entry(b,i,!publish),
                desk_entry(b,i,publish))!=GT_WRITE_DONE) return false;
        ++desk.stores;
    }
    return desk_invalidate() && desk_vector(publish) && desk_live(DESK_ORIGINAL);
}

static bool desk_begin(void)
{
    if (!desk_available() || desk.active || desk.bound || desk.front!=DESK_ORIGINAL ||
        !desk_live(DESK_ORIGINAL) || !desk_bind(true)) return desk_fail();
    desk.bound=desk.active=true;
    if (!desk_event_start(true)) return desk_fail();
#if defined(SRVROS_AIR71_INPUT) || defined(SRVROS_AIR72_INPUT)
    air62_input_begin();
#endif
    ++desk.sessions;
    desk_damage(0,0,DESK_WIDTH,DESK_HEIGHT);
    return true;
}

static bool desk_frame(const void *src,uint64_t pitch)
{
    if (!desk_active() || !src || pitch!=DESK_WIDTH*4 || !desk.bound || !desk_live(desk.front))
        return desk_fail();
    ++desk.requests;
    desk.frame_start=desk_clock();
    desk.tiles_before=desk.tiles;
    desk.checkpoint_max=0;
    if (!desk.changed) {
        ++desk.noops;
        desk_record_gap(0,0);
        return true;
    }
    if (!desk_event_idle() || !desk_vector(true)) return desk_fail();
    unsigned back=desk.front==0 ? 1 : 0;
    const struct bdw_band target={desk.image[back],DESK_PAGES};
    if (!bdw_surface_update(DESK_PANEL,&desk.damage,back,&target,1,src,pitch*DESK_HEIGHT,
                            desk_row_held,desk_flush,&desk.tiles)) return desk_fail();
    desk_fence();
    if (!desk_switch(back)) return desk_fail();
    ++desk.frames;
    desk.changed=false;
    return true;
}

#ifdef SRVROS_AIR72_DIM
/* The compositor is frozen under its existing presentation lease. Keep
 * CPU staging, both pinned images, their damage and the current front.
 * While the panel is dark no private surface may remain reachable by
 * scanout. Power-loss recovery must first reconstruct the original pipe,
 * timing and GGTT. Never assume firmware preserved any of those. */
static bool desk_lid_blank(bool blank)
{
    if (!desk_active()) return false;
    if (blank) {
        if (desk.parked || !desk.bound || !desk_live(desk.front) ||
            !desk_vector(true) || !desk_event_idle() || !desk_blank(true)) return false;
        desk.saved_front=desk.front;
        if ((desk.front!=DESK_ORIGINAL && !desk_switch(DESK_ORIGINAL)) ||
            !desk_live(DESK_ORIGINAL) || !desk_event_stop() || !desk_bind(false)) return desk_fail();
        desk.bound=false;
        desk.parked=true;
        return true;
    }
    if (desk.parked) {
        if (desk.bound || desk.front!=DESK_ORIGINAL || desk.saved_front>DESK_ORIGINAL ||
            !desk_live(DESK_ORIGINAL) || !desk_bind(true)) return desk_fail();
        desk.bound=true;
        if (!desk_event_start(false) ||
            (desk.saved_front!=DESK_ORIGINAL && !desk_switch(desk.saved_front)) ||
            !desk_live(desk.saved_front) || !desk_vector(true)) return desk_fail();
        desk.parked=false;
    }
    /* Retrying an uncertain backlight change must never replay a flip. */
    return desk_blank(false);
}
#endif

static bool desk_end(void)
{
#if defined(SRVROS_AIR71_INPUT) || defined(SRVROS_AIR72_INPUT)
    desk_input=air62_input_end();
#endif
#ifdef SRVROS_AIR72_DIM
    if (desk.parked && !desk_lid_blank(false)) return desk_fail();
#endif
#if defined(SRVROS_AIR72_DIM) || defined(SRVROS_AIR71_SERVICES)
    if (!desk_dim_end()) return desk_fail();
#endif
    if (!desk_active() || !desk.bound || !desk_live(desk.front) ||
        (desk.front!=DESK_ORIGINAL && !desk_switch(DESK_ORIGINAL)) ||
        !desk_live(DESK_ORIGINAL) || !desk_event_stop() || !desk_bind(false)) return desk_fail();
    desk.bound=desk.active=desk.changed=false;
    return true;
}

static const struct display_present_backend desk_backend={
#ifdef SRVROS_AIR72_DIM
    .blank=desk_lid_blank,.idle_dim=desk_idle_dim,.brightness=desk_brightness,
#elif defined(SRVROS_AIR71_SERVICES)
    .brightness=desk_brightness,
#endif
    .prepare=desk_prepare,.available=desk_available,.active=desk_active,
    .begin=desk_begin,.frame=desk_frame,.end=desk_end,.damage=desk_damage,.set_checkpoint=desk_checkpoint
};
