/* Single CPU. All writers run with IF clear. No allocation or console I/O
 * during capture. Discard ambiguous spans across intervening ISR entries. */
#include "pro121_jitter.h"
struct jitter_context {
    uint64_t start, duration, call_start, call_duration;
    unsigned site, spans, user, calls, irqs, last, completed;
};
static struct {
    struct jitter_context pending, samples[TICK_CAP];
    struct { unsigned depth; uint64_t start, epoch; } mask[JITTER_SITES];
    uint64_t epoch, entered, rejected, total, other_irqs;
    unsigned code;
} jitter;

static inline bool jitter_enabled(void) {
    return __atomic_load_n(&tick_audit.active,__ATOMIC_ACQUIRE);
}
static inline bool jitter_masked(void) {
    uint64_t flags;
    __asm__ volatile("pushfq; popq %0":"=r"(flags)::"memory");
    return !(flags&512);
}
uint64_t pro121_startup_stamp(void) {
    return jitter_enabled() && jitter_masked()?tick_stamp():0;
}
#include "pro121_window.inc"

struct combined_counts pro121_counts(void) {
    return (struct combined_counts){windows.totals[WIN_HALT],windows.totals[WIN_RETURN],
                                   windows.totals[WIN_SWITCH],jitter.other_irqs};
}
/* Offline, after IRQ capture closes. Include the gap following a copy even
 * if no timer handler could enter while the framebuffer was being written. */
void pro121_frame_ticks(unsigned index,uint64_t start,uint64_t end) {
    uint64_t prior=0,inside=0,next=0,peak=0,last=0;
    for(unsigned i=0;i<tick_audit.count;i++) {
        uint64_t at=tick_audit.samples[i].entry;
        if(at<start)prior=at;
        else {
            if(last && at-last>peak)peak=at-last;
            if(at>end) { next=at;break; }
            inside++;
        }
        last=at;
    }
    console_printf("pro121-frame-ticks: %u %u %u %u %u\n",(uint64_t)index,prior,inside,next,peak);
}

void jitter_mask_begin(unsigned site) {
    if(!jitter_enabled() || !jitter_masked())return;
    if(!jitter.mask[site].depth++) {
        jitter.mask[site].epoch=jitter.epoch;
        jitter.mask[site].start=tick_stamp();
    }
}
static void jitter_span(unsigned site,uint64_t start,uint64_t end) {
    struct jitter_context *c=&jitter.pending;
    if(end<=start) {jitter.rejected++;return;}
    c->spans++;
    jitter.total++;
    if(end-start>c->duration) {
        c->site=site+1;
        c->start=start;
        c->duration=end-start;
    }
}
void jitter_mask_end(unsigned site) {
    if(!jitter_enabled() || !jitter_masked())return;
    if(!jitter.mask[site].depth) {jitter.rejected++;return;}
    if(--jitter.mask[site].depth)return;
    if(jitter.mask[site].epoch!=jitter.epoch) {jitter.rejected++;return;}
    jitter_span(site,jitter.mask[site].start,tick_stamp());
}

/* A syscall envelope can include IF=1. Do not count it as a masked span.
 * Never retain user addresses, arguments or an unbounded syscall number. */
uint64_t jitter_enter(uint64_t vector,uint64_t number,unsigned user,uint64_t flags) {
    if(!jitter_enabled() || !jitter_masked())return 0;
    ++jitter.epoch;
    window_dispatch(vector);
    if(vector==32) {
        if(tick_audit.count<TICK_CAP)tick_audit.saved_if[tick_audit.count]=1+((flags>>9)&1);
        jitter.pending.user=user;return 0;
    }
    if(vector==128) {
        jitter.pending.calls++;
        jitter.code=257+(number<256?(unsigned)number:256);
    } else {
        jitter.pending.irqs++;jitter.other_irqs++;
        jitter.code=(unsigned)vector+1;
    }
    jitter.pending.last=jitter.code;
    jitter.entered=tick_stamp();
    return jitter.epoch;
}
void jitter_leave(uint64_t token) {
    if(!token || !jitter_enabled() || !jitter_masked() || token!=jitter.epoch)return;
    uint64_t end=tick_stamp();
    if(end<=jitter.entered)return;
    jitter.pending.completed=jitter.code;
    jitter.pending.call_start=jitter.entered;
    jitter.pending.call_duration=end-jitter.entered;
}

static void jitter_save(unsigned n) {
    jitter.samples[n]=jitter.pending;
    window_save(n);
    jitter.pending=(struct jitter_context){0};
}

static uint64_t jitter_gap(unsigned n) {
    return tick_audit.samples[n].entry-tick_audit.samples[n-1].entry;
}
/* Pick both tails after closing, without assuming the native TSC frequency. */
static void jitter_report(unsigned count) {
    window_summary();
    console_printf("pro121-jitter: v=1 ticks=%u spans=%u rejected=%u\n",
        (uint64_t)count,jitter.total,jitter.rejected);
    for(unsigned high=0;high<2;high++) {
        unsigned best[8]={0};
        for(unsigned i=1;i<count;i++) {
            unsigned candidate=i;
            for(unsigned j=0;j<8 && candidate;j++) {
                if(!best[j] || (high?jitter_gap(candidate)>jitter_gap(best[j]):
                                    jitter_gap(candidate)<jitter_gap(best[j]))) {
                    unsigned swap=best[j];best[j]=candidate;candidate=swap;
                }
            }
        }
        for(unsigned j=0;j<8;j++) {
            unsigned i=best[j];
            window_report(i);
            const struct jitter_context *c=&jitter.samples[i];
            console_printf("pro121-edge: %u %u %u %u %u %u %u %u %u %u %u %u %u %u %u %u\n",
                (uint64_t)high,(uint64_t)i,tick_audit.samples[i].entry,jitter_gap(i),
                i+1<count?jitter_gap(i+1):0,(uint64_t)c->user,(uint64_t)c->calls,
                (uint64_t)c->irqs,(uint64_t)c->last,(uint64_t)c->completed,
                c->call_start,c->call_duration,(uint64_t)c->spans,(uint64_t)c->site,
                c->start,c->duration);
        }
    }
}
