#include "pro112_limits.h"
#ifdef SRVROS_PRO112_APPS
#include "pro112_live.h"
struct pipeline112_frame pipeline112[PRO112_CLIENT_LIMIT];
#endif
/* Pro11,2 one-shot adaptation of the Air primary flip. No change to stride,
 * fences, timing, offsets or control. Never unbind on an uncertain latch. */
enum { FP112_PRIVATE=SLOT112*4096, FP112_SURF=0x7019c, FP112_LIVE=0x701ac,
       FP112_COUNT=0x70044, FP112_FRAME=0x70040, FP112_SPAN=LIVE+128 };
#ifdef SRVROS_PRO112_MOTION
#include "pro112_motion.h"
extern bool pro112_motion_draw(uint64_t,uint64_t,unsigned,unsigned);
#ifdef SRVROS_PRO112_LIVE
enum { FP112_N=PRO112_CLIENT_LIMIT+1 };
#else
enum { FP112_N=M112_N+1 };
#endif
#else
enum { FP112_N=2 };
#endif
enum { FP112_ORIGINAL=RH112_FLUSH+1 };
_Static_assert(FP112_SPAN<=(unsigned)SLOT112_PAGES && FP112_SPAN<=6*1024 &&
               !(FP112_PRIVATE&0x3ffff) && COUNT(wake_pages112)==FP112_ORIGINAL+6,"Retina flip coverage");
/* Keep the initial observation and the current/previous state. No trace
 * allocation or formatted output while the interactive plane is live. */
#ifdef SRVROS_PRO112_INTERACTIVE
enum { FP112_RECORDS=3 };
static inline unsigned fp112_idx(unsigned n) { return n ? 1+(n&1) : 0; }
#else
enum { FP112_RECORDS=FP112_N };
static inline unsigned fp112_idx(unsigned n) { return n; }
#endif
static struct {
    unsigned arms,latches,spans,total;
#if defined(SRVROS_PRO112_COMPOSITE) || defined(SRVROS_PRO112_PRESENT)
    unsigned produced;
    bool refused;
#endif
    uint32_t count[FP112_RECORDS+1],first[FP112_RECORDS],latch[FP112_RECORDS],last[FP112_RECORDS];
#ifdef SRVROS_PRO112_INTERACTIVE
    unsigned waits[4];
#endif
} fp112;
#ifdef PRO112_HOST
static uint32_t fp112_original(unsigned);
static void fp112_store(uint32_t);
static bool fp112_pause(void);
#else
static uint32_t fp112_original(unsigned i) {
    return ((volatile const uint32_t *)(WAKE112_VA+FP112_ORIGINAL*4096))[i];
}
static void fp112_store(uint32_t address) {
    *(volatile uint32_t *)(WINDOW+6*4096+0x19c)=address;
}
static bool fp112_pause(void) { return timer_delay_us(100); }
#endif
/* n is the number of completed surface changes. */
static uint32_t fp112_surface(unsigned n) {
    if (!n || n==fp112.total) return 0;
    return FP112_PRIVATE+((n-1)&1)*SLOT112_PAGES*4096;
}
#if defined(SRVROS_PRO112_STARTUP) && !defined(SRVROS_PRO112_INTERACTIVE)
#include "pro112_startup.inc"
#endif
static bool fp112_page(void) {
    return wake_owner112 && wake_owner112->flip_window && pages[6]==0x70000 &&
        vmm_kernel_mmio_page_matches(wake_owner112->cr3,WINDOW+6*4096,BASE+0x70000,39,true);
}
/* Keep checking the restored count during reverse GGTT writes. The
 * ordinary route guard also verifies both programmed and live addresses. */
static bool fp112_return_valid(void) {
    return fp112.spans<=fp112.total || (fp112_page() && fp112.latches==fp112.total &&
           load(FP112_COUNT)==fp112.count[fp112_idx(fp112.total)] && !load(FP112_SURF) && !load(FP112_LIVE));
}
static bool fp112_state(struct hsw_wake_result *r,const struct hsw_wake_io *io,unsigned n) {
    return n<=fp112.total && fp112.arms==n && fp112.latches==n && fp112_page() &&
        wake_owner112->expected_surface==fp112_surface(n) &&
        load(FP112_COUNT)==fp112.count[fp112_idx(n)] && rh112_guard(r,io) &&
        pro112_pinned(rh112.base,rh112.ticket) && load(FP112_COUNT)==fp112.count[fp112_idx(n)] &&
        hsw_wake_held(r,io);
}
static bool fp112_coverage(struct hsw_wake_result *r,const struct hsw_wake_io *io,unsigned n) {
    if (!fp112_state(r,io,n)) return false;
    for (unsigned j=0;j<6;j++) if (wake_pages112[FP112_ORIGINAL+j]!=0x200000+j*4096) return false;
    for (unsigned i=0;i<FP112_SPAN;i++) {
        uint32_t src=entries112[i];
        if (!(src&1) || fp112_original(i)!=src) return false;
        for (unsigned slot=0;slot<FRAME112_COUNT;slot++) {
            unsigned k=slot*SLOT112_PAGES+i;
            uint32_t dst=i<LIVE ? (uint32_t)rh112.base+4096*(slot*LIVE+i)+1 : entries112[SLOT112+k];
            if (!(dst&1) || lease112.copy[k+1]!=dst || rh112_read(k+1)!=dst) return false;
        }
    }
    if (!fp112_state(r,io,n)) return false;
    fp112.spans++;
    return true;
}
#ifdef SRVROS_PRO112_POINTER
#include "pro112_pointer.h"
static uint64_t ptr112_arm;
#endif
static bool fp112_one(struct hsw_wake_result *r,const struct hsw_wake_io *io,unsigned n) {
    if (n>=fp112.total || !fp112_coverage(r,io,n)) return false;
    uint32_t from=fp112_surface(n),to=fp112_surface(n+1);
    if (from==to) return false;
    unsigned hold=to ? 300 : 3;
#ifdef SRVROS_PRO112_MOTION
    if (to) {
        if (to!=FP112_PRIVATE+(n&1)*SLOT112_PAGES*4096) return false;
#ifndef SRVROS_PRO112_LIVE
        bool drawn=pro112_motion_draw(rh112.base,rh112.ticket,n,n&1);
#if defined(SRVROS_PRO112_COMPOSITE) || defined(SRVROS_PRO112_PRESENT)
        if (!drawn) {
            /* No plane store for this frame. Revalidate the previous
             * latch and all three spans before a normal handback. Never
             * try this after an uncertain store, count or address. */
            fp112.refused=true;
            fp112.spans--;
            fp112.total=n ? n+1 : 0;
            if (!n) return true; /* Final coverage below checks firmware. */
            if (!fp112_coverage(r,io,n)) return false;
            to=0;
            hold=3;
        } else fp112.produced++;
#else
        if (!drawn) return false;
#endif
#endif
        if (!fp112_state(r,io,n)) return false;
        if (to) hold=0;
    }
#endif
#if defined(SRVROS_PRO112_STARTUP) && !defined(SRVROS_PRO112_INTERACTIVE)
#ifndef SRVROS_PRO112_IMMEDIATE
    if (to && n<2) hold=36;
#endif
    struct start112_trace *trace=n<START112_EARLY ? &startup112[n] : !to ? &startup112[START112_EARLY] : NULL;
    if (trace) *trace=(struct start112_trace){0};
#endif
#ifdef SRVROS_PRO112_APPS
    if (to && n<PRO112_CLIENT_LIMIT) pipeline112[n].armed=timer_monotonic_us();
#endif
    uint32_t first=load(FP112_FRAME),previous=first;
    if ((n && first<fp112.last[fp112_idx(n-1)]) || first>=UINT32_MAX-hold-40) return false;
    fp112.first[fp112_idx(n)]=first;
    fp112.arms++;
#if defined(SRVROS_PRO112_STARTUP) && !defined(SRVROS_PRO112_INTERACTIVE)
    if (trace) trace->before=start112_lo();
#endif
#ifdef SRVROS_PRO112_POINTER
    ptr112_arm=timer_monotonic_us();
#endif
    fp112_store(to);
    if (load(FP112_SURF)!=to) return false;
#if defined(SRVROS_PRO112_STARTUP) && !defined(SRVROS_PRO112_INTERACTIVE)
    if (trace) trace->after=start112_hi();
#endif
    for (unsigned poll=0;poll<HSW_HELD_US/100;poll++) {
        if (!fp112_pause() || !hsw_wake_held(r,io) || !fp112_page()) return false;
#ifdef SRVROS_PRO112_POINTER
        if (to && poll<160 && poll%5==0) ptr112_peek(PTR112_SERVICE);
#endif
#if defined(SRVROS_PRO112_STARTUP) && !defined(SRVROS_PRO112_INTERACTIVE)
        struct start112_poll sample={0};
        if (trace && fp112.latches==n) sample.lo=start112_lo();
#endif
        uint32_t live=load(FP112_LIVE),delta=load(FP112_COUNT)-fp112.count[fp112_idx(n)];
        uint32_t frame=load(FP112_FRAME);
#if defined(SRVROS_PRO112_STARTUP) && !defined(SRVROS_PRO112_INTERACTIVE)
        if (trace && fp112.latches==n) {
            sample.hi=start112_hi();
            sample.live=live;
            sample.delta=delta;
            sample.frame=frame;
            trace->polls++;
            if (!trace->first_new) {
                if (live==to) {
                    trace->first_new=trace->polls;
                    trace->changed=sample;
                } else trace->old=sample;
            }
        }
#endif
        if (delta>1 || frame<previous || frame-first>hold+6 ||
            (live!=from && live!=to) || load(FP112_SURF)!=to) return false;
        previous=frame;
        if (fp112.latches==n) {
            if (frame-first>4) return false;
            if (live!=to || delta!=1 || frame==first) continue;
#if defined(SRVROS_PRO112_STARTUP) && !defined(SRVROS_PRO112_INTERACTIVE)
            if (trace) trace->accepted=sample;
#endif
#ifdef SRVROS_PRO112_APPS
            if (to && n<PRO112_CLIENT_LIMIT) pipeline112[n].accepted=timer_monotonic_us();
#endif
            fp112.latch[fp112_idx(n)]=frame;
#ifdef SRVROS_PRO112_INTERACTIVE
            fp112.waits[frame-first-1]++;
#endif
            fp112.latches++;
            wake_owner112->expected_surface=to;
        }
        if (live!=to || delta!=1) return false;
        if (frame-fp112.latch[fp112_idx(n)]>=hold) {
            fp112.last[fp112_idx(n)]=frame;
            fp112.count[fp112_idx(n+1)]=fp112.count[fp112_idx(n)]+1;
            return fp112_state(r,io,n+1);
        }
    }
    return false;
}
#ifdef SRVROS_PRO112_LIVE
#include "pro112_live.inc"
#endif
static bool fp112_pair(struct hsw_wake_result *r,const struct hsw_wake_io *io) {
    if (rh112.bound!=RAM112_PAGES || rh112.restored || rh112.flushes!=1 || fp112.arms || !fp112_page())
        return false;
    fp112.count[fp112_idx(0)]=load(FP112_COUNT);
    if (fp112.count[fp112_idx(0)]>=UINT32_MAX-FP112_N) return false;
    fp112.total=FP112_N;
#ifdef SRVROS_PRO112_LIVE
    extern bool pro112_live_clear(uint64_t,uint64_t);
    return live112_session(r,io) && pro112_live_clear(rh112.base,rh112.ticket);
#else
    for (unsigned n=0;n<fp112.total;n++) {
#ifdef SRVROS_PRO112_MOTION
        /* Leave a full second for normal restoration if cadence slips.
         * A shortened sequence is recorded and rejected by replay. */
        if (n && r->last-r->start>=HSW_HELD_US-1000000) fp112.total=n+1;
#endif
        if (!fp112_one(r,io,n)) return false;
    }
    return fp112_coverage(r,io,fp112.total);
#endif
}
static void fp112_report(void) {
#ifdef SRVROS_PRO112_MOTION
    unsigned end=fp112.latches;
#ifdef SRVROS_PRO112_LIVE
    console_printf("pro112-live: submitted=%u checkpoints=%u returned=%u compared=%u retired=%u uncertain=%u\n",
        (uint64_t)live112.submitted,(uint64_t)live112.checkpoints,(uint64_t)live112.returned,
        (uint64_t)live112.compared,(uint64_t)live112.retired,(uint64_t)live112.uncertain);
#endif
#ifdef SRVROS_PRO112_COMPOSITE
    console_printf("pro112-composite: v=1 scene=deskd logical=1440x900 scale=2 produced=%u refused=%u\n",
                   (uint64_t)fp112.produced,(uint64_t)fp112.refused);
#endif
    console_printf("pro112-motion: v=1 arms=%u latches=%u spans=%u pages=5303 count0=%u count1=%u first=%u last=%u\n",
        (uint64_t)fp112.arms,(uint64_t)end,(uint64_t)fp112.spans,(uint64_t)fp112.count[fp112_idx(0)],
        (uint64_t)fp112.count[fp112_idx(end)],(uint64_t)fp112.first[fp112_idx(0)],(uint64_t)(end ? fp112.last[fp112_idx(end-1)] : 0));
#ifdef SRVROS_PRO112_INTERACTIVE
    console_printf("pro112-latches: one=%u two=%u three=%u four=%u restored=%u\n",
        (uint64_t)fp112.waits[0],(uint64_t)fp112.waits[1],(uint64_t)fp112.waits[2],(uint64_t)fp112.waits[3],
        (uint64_t)(end ? fp112.last[fp112_idx(end-1)]-fp112.latch[fp112_idx(end-1)] : 0));
#else
    /* Four 16-bit samples per line, low sample first. High byte is the
     * gap before arming, low byte the wait for the live address. */
    for (unsigned i=0;i<end;i+=4) {
        uint64_t word=0;
        for (unsigned j=i;j<i+4 && j<end;j++) {
            unsigned gap=j ? fp112.first[fp112_idx(j)]-fp112.last[fp112_idx(j-1)] : 0;
            unsigned delay=fp112.latch[fp112_idx(j)]-fp112.first[fp112_idx(j)];
            word|=(uint64_t)(((gap>255 ? 255 : gap)<<8)|delay)<<(16*(j-i));
        }
        console_printf("pro112-motion-frames: index=%u data=%x\n",(uint64_t)i,word);
    }
#if defined(SRVROS_PRO112_STARTUP) && !defined(SRVROS_PRO112_INTERACTIVE)
    start112_report();
#endif
#endif
#else
    console_printf("pro112-flip: v=2 arms=%u latches=%u spans=%u pages=5303 count0=%u count1=%u count2=%u first0=%u latch0=%u last0=%u first1=%u latch1=%u last1=%u\n",
        (uint64_t)fp112.arms,(uint64_t)fp112.latches,(uint64_t)fp112.spans,
        (uint64_t)fp112.count[fp112_idx(0)],(uint64_t)fp112.count[fp112_idx(1)],(uint64_t)fp112.count[fp112_idx(2)],
        (uint64_t)fp112.first[fp112_idx(0)],(uint64_t)fp112.latch[fp112_idx(0)],(uint64_t)fp112.last[fp112_idx(0)],
        (uint64_t)fp112.first[fp112_idx(1)],(uint64_t)fp112.latch[fp112_idx(1)],(uint64_t)fp112.last[fp112_idx(1)]);
#endif
}
