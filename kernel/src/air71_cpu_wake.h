#ifndef SRVROS_AIR71_CPU_WAKE_H
#define SRVROS_AIR71_CPU_WAKE_H
#include <stdbool.h>
#include <stdint.h>

/* Diagnostic ELF only. A legacy interrupt line is not a device identity.
 * Slot 16 is the spurious vector. No I/O or tracing inside the handler. */
/* Shadow classification only. The scheduler still processes every tick.
 * ready/net/io are overlapping vetoes. A long gap means no other known
 * deadline until at least four more ticks after this one. */
struct tick_counts {
    uint64_t clear, sleep_only, other_due, veto, ready, net, io, clear_long, sleep_long;
};
struct tick_observation {
    bool timer, net, ready, io, sleep_due, other_due, near;
    bool usb_due, other_wait;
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
struct wake_counts {
    uint64_t lines[17];
    struct tick_counts ticks;
    struct usb_counts usb;
    struct hub_counts hub;
    struct wait_counts waits;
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
