#ifndef SRVROS_AIR71_CPU_WAKE_H
#define SRVROS_AIR71_CPU_WAKE_H
#include <stdbool.h>
#include <stdint.h>
#include "air71_timer.h"

/* Diagnostic ELF only. A legacy interrupt line is not a device identity.
 * Slot 16 is the spurious vector. No I/O or tracing inside the handler. */
/* Shadow classification only. The scheduler still processes every tick.
 * ready/net/io are overlapping vetoes. A long gap means no other known
 * deadline until at least four more ticks after this one. */
struct tick_counts {
    uint64_t clear, sleep_only, other_due, veto, ready, net, io, clear_long, sleep_long;
};
struct tick_observation {
    bool paired, timer, net, ready, io, sleep_due, other_due, near;
    bool usb_due, other_wait, target_expired, preidle_expired;
    uint64_t now, stamp_us, nearest, owner;
};
extern struct tick_observation air71_tick;
bool air71_short_sleep(bool (*condition)(void *), void *arg);
static inline void tick_deadline(struct tick_observation *o, uint64_t now,
                                 uint64_t deadline, bool short_sleep) {
    if (!deadline) return;
    if (deadline > now) {
        if (deadline-now < 4) o->near=true;
    } else if (short_sleep && deadline == now) o->sleep_due=true;
    else o->other_due=true; /* never discount an overdue wait */
}
static inline void tick_classify(struct tick_counts *c, const struct tick_observation *o) {
    if (!o->timer) return;
    if (o->ready || o->net || o->io) {
        c->veto++;
        c->ready+=o->ready;
        c->net+=o->net;
        c->io+=o->io;
    } else if (o->other_due) c->other_due++;
    else if (o->sleep_due) {
        c->sleep_only++;
        if (!o->near) c->sleep_long++;
    } else {
        c->clear++;
        if (!o->near) c->clear_long++;
    }
}
bool air71_usb_wait(bool (*condition)(void *));
struct usb_counts {
    uint64_t due, alone, with_sleep;
    uint64_t passes, quiet, events, transfers, hid, pad, storage, hub;
    uint64_t submits, hub_requests, repeat_armed, repeat_due, guarded;
};
struct hub_counts {
    uint64_t start_us, last_tick, seen, status[3];
    uint64_t requests, slowed, deferred, replies, changed, connection, flagged, errors, timeouts;
};
struct wait_counts {
    uint64_t short_blocks, short_due, extended, on_time, late, early;
};
/* One outstanding forecast per uninterrupted run of clear timer returns.
 * Store only the lifetime identity of the earliest waiter, never a pointer. */
struct forecast_counts {
    uint64_t gap[5], farther, absent, max_gap;
    uint64_t issued, matched, interrupted, busy, changed, late;
    uint64_t timed, error_sum, max_early, max_late, over_ms;
    uint64_t target, owner, start_tick, start_us;
};
static inline void forecast_interrupt(struct forecast_counts *f) {
    if (f->target) { f->interrupted++; f->target=0; }
}
static inline void forecast_match(struct forecast_counts *f,const struct tick_observation *o) {
    f->matched++;
    uint64_t ticks=f->target-f->start_tick;
    if (!f->start_us || o->stamp_us<f->start_us || ticks>UINT64_MAX/10000) return;
    uint64_t expected=ticks*10000, actual=o->stamp_us-f->start_us;
    uint64_t error=actual>expected ? actual-expected : expected-actual;
    uint64_t *peak=actual>expected ? &f->max_late : &f->max_early;
    if (error>*peak) *peak=error;
    f->timed++;
    f->error_sum+=error;
    f->over_ms+=error>1000;
}
static inline void forecast_tick(struct forecast_counts *f,const struct tick_observation *o) {
    if (!o->timer) return;
    bool busy=o->ready || o->net || o->io;
    bool clear=!busy && !o->sleep_due && !o->other_due;
    if (f->target) {
        bool retain=false;
        if (o->now>f->target) f->late++;
        else if (busy) f->busy++;
        else if (o->now==f->target && o->target_expired) forecast_match(f,o);
        else if (!clear || o->nearest!=f->target || o->owner!=f->owner) f->changed++;
        else retain=true; /* Keep the original prediction across intermediate ticks. */
        if (!retain) f->target=0;
    }
    if (!clear) return;
    if (o->nearest<=o->now) { f->absent++; return; }
    uint64_t gap=o->nearest-o->now;
    if (gap<=5) f->gap[gap-1]++;
    else f->farther++;
    if (gap>f->max_gap) f->max_gap=gap;
    if (!f->target) {
        f->issued++;
        f->target=o->nearest;
        f->owner=o->owner;
        f->start_tick=o->now;
        f->start_us=o->stamp_us;
    }
}
/* Observe two separate HLT returns. Never reprogram or suppress an IRQ. */
enum preidle_phase { PRE_NONE, PRE_FIRST, PRE_RECHECK, PRE_SECOND };
struct preidle_counts {
    uint64_t issued, clear, reentered, matched, interrupted, switched, busy, changed, wrong_tick;
    uint64_t timed, span_error, max_error, remaining_sum, shortest, longest, under_20ms, under_19ms;
    uint64_t tick, tick_us, start_us, entry_us, target, owner;
    enum preidle_phase phase;
    struct timer_plan plan;
};
static inline void preidle_cancel(struct preidle_counts *p,uint64_t *reason) {
    if (p->phase!=PRE_NONE) { (*reason)++; p->phase=PRE_NONE; }
}
static inline void preidle_tick(struct preidle_counts *p,const struct tick_observation *o) {
    if (p->phase==PRE_NONE) return;
    if (!o->timer) { preidle_cancel(p,&p->interrupted); return; }
    if (o->ready || o->net || o->io) { preidle_cancel(p,&p->busy); return; }
    if (p->phase==PRE_FIRST && o->now==p->target-1) {
        if (o->sleep_due || o->other_due || o->nearest!=p->target || o->owner!=p->owner) {
            preidle_cancel(p,&p->changed);
            return;
        }
        p->clear++;
        p->phase=PRE_RECHECK;
        return;
    }
    if (p->phase!=PRE_SECOND || o->now!=p->target) {
        preidle_cancel(p,&p->wrong_tick);
        return;
    }
    if (!o->preidle_expired) { preidle_cancel(p,&p->changed); return; }
    p->phase=PRE_NONE;
    p->matched++;
    if (!p->start_us || p->entry_us<p->start_us || o->stamp_us<=p->entry_us) return;
    uint64_t span=o->stamp_us-p->start_us, remaining=o->stamp_us-p->entry_us;
    uint64_t error=span>20000 ? span-20000 : 20000-span;
    p->timed++;
    air71_check_plan(&p->plan,o->stamp_us);
    p->span_error+=error;
    if (error>p->max_error) p->max_error=error;
    p->remaining_sum+=remaining;
    if (!p->shortest || remaining<p->shortest) p->shortest=remaining;
    if (remaining>p->longest) p->longest=remaining;
    p->under_20ms+=remaining<20000;
    p->under_19ms+=remaining<19000;
}
struct wake_counts {
    uint64_t lines[17];
    struct tick_counts ticks;
    struct usb_counts usb;
    struct hub_counts hub;
    struct wait_counts waits;
    struct forecast_counts forecast;
    struct preidle_counts preidle;
};
static inline void usb_deadline_record(struct usb_counts *u, const struct tick_observation *o) {
    if (!o->timer || !o->usb_due) return;
    u->due++;
    if (o->other_wait || o->ready || o->net || o->io) return;
    if (o->sleep_due) u->with_sleep++;
    else u->alone++;
}
extern struct wake_counts air71_wakes;
extern bool air71_counting;
extern const char air71_after_hlt[];
static inline void wake_record(struct wake_counts *c, uint64_t vector, uint64_t cs,
                               uint64_t rip, uint64_t resume) {
    if ((cs & 3) || rip != resume) return;
    if (vector >= 32 && vector < 48) c->lines[vector-32]++;
    else if (vector == 255) c->lines[16]++;
}

/* Inventory from the already checksummed MADT. This unit uses only local
 * APIC entries. Refuse x2APIC records and unsupported IDs, never truncate. */
struct wake_inventory { uint32_t enabled, disabled; bool valid; };
extern struct wake_inventory air71_inventory;
static inline struct wake_inventory wake_inventory(const uint8_t *p, uint32_t n) {
    struct wake_inventory out = {0};
    while (n) {
        if (n < 2 || p[1] < 2 || p[1] > n || p[0] == 9) return out;
        if (p[0] == 0) {
            if (p[1] != 8) return out;
            if (p[4] & 1) {
                if (p[3] >= 32 || (out.enabled & (1u << p[3]))) return out;
                out.enabled |= 1u << p[3];
            } else out.disabled++;
        }
        n -= p[1];
        p += p[1];
    }
    out.valid = out.enabled != 0;
    return out;
}
#endif
