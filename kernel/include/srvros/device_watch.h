#pragma once
#include <stdbool.h>
#include <stdint.h>

/* One zeroed, permanently retained object per operation. The supervisor
 * owns everything except the atomic mailbox. The producer reports actual
 * progress, and requests closure only after independently retiring work.
 * No reuse, no allocation, no IRQ or scheduler dependencies. */
enum watch_state {
    WATCH_OFF, WATCH_LIVE, WATCH_CLOSING, WATCH_DONE, WATCH_TRIPPING,
    WATCH_BLOCKED, WATCH_UNCERTAIN, WATCH_STOPPING
};

/* Copied by the supervisor from its prepared job before publication.
 * The requester alone does not distinguish old and reopened domains. */
struct watch_target {
    uint64_t generation;
    uint16_t requester;
    /* A nonzero vector names the already reserved remapped MSI. */
    uint16_t domain;
    uint8_t vector,interrupt_index;
};

struct device_watch {
    _Alignas(64) uint64_t mailbox;
    const struct device_watch *self;
    struct watch_target target;
    /* Optional permanent fault latch. Set its address before start.
     * A trapped supervisor cannot update its own live mailbox. */
    const unsigned *failure;
    uint64_t seen, start, last, advanced, gap, limit;
    bool (*block)(void *);
    void *ctx;
};

/* Supervisor CPU only. Use a single monotonically increasing local
 * clock. A stalled clock needs an independent spin bound or watchdog. */
bool device_watch_start(struct device_watch *, struct watch_target, uint64_t now,
                        uint64_t max_gap, uint64_t limit, bool (*block)(void *), void *ctx);
enum watch_state device_watch_poll(struct device_watch *, uint64_t now);

/* Single producer. A positive return is only an accepted notification.
 * Only WATCH_DONE acknowledges closure. Never use a sampled state as
 * mutual exclusion against ongoing revocation. */
bool device_watch_progress(struct device_watch *);
bool device_watch_close(struct device_watch *);
/* Request terminal denial from CPU0 without acquiring the AP's queue
 * or waiting for it. Only the supervisor can attest to the result. */
static inline bool device_watch_stop(struct device_watch *w) {
    if (!w) return false;
    uint64_t old=__atomic_load_n(&w->mailbox,__ATOMIC_ACQUIRE);
    if ((old&7u)!=WATCH_LIVE || w->self!=w) return false;
    return __atomic_compare_exchange_n(&w->mailbox,&old,WATCH_STOPPING,false,
                                        __ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);
}
static inline bool device_watch_failed(const struct device_watch *w) {
    return w->failure && __atomic_load_n(w->failure,__ATOMIC_ACQUIRE);
}

static inline enum watch_state device_watch_state(const struct device_watch *w) {
    if (!w) return WATCH_OFF;
    uint64_t mail=__atomic_load_n(&w->mailbox,__ATOMIC_ACQUIRE);
    if (!mail || w->self!=w) return WATCH_OFF;
    enum watch_state state=mail&7u;
    if ((state==WATCH_LIVE || state==WATCH_CLOSING || state==WATCH_TRIPPING || state==WATCH_STOPPING) && device_watch_failed(w))
        return WATCH_UNCERTAIN;
    return state;
}
