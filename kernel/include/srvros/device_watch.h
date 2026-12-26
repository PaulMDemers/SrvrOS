#pragma once
#include <stdbool.h>
#include <stdint.h>

/* One zeroed, permanently retained object per operation. The supervisor
 * owns everything except the atomic mailbox. The producer reports actual
 * progress, and requests closure only after independently retiring work.
 * No reuse, no allocation, no IRQ or scheduler dependencies. */
enum watch_state {
    WATCH_OFF, WATCH_LIVE, WATCH_CLOSING, WATCH_DONE, WATCH_TRIPPING,
    WATCH_BLOCKED, WATCH_UNCERTAIN
};

/* Copied by the supervisor from its prepared job before publication.
 * The requester alone does not distinguish old and reopened domains. */
struct watch_target {
    uint64_t generation;
    uint16_t requester;
};

struct device_watch {
    _Alignas(64) uint64_t mailbox;
    const struct device_watch *self;
    struct watch_target target;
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
static inline enum watch_state device_watch_state(const struct device_watch *w) {
    if (!w) return WATCH_OFF;
    uint64_t mail=__atomic_load_n(&w->mailbox,__ATOMIC_ACQUIRE);
    return mail && w->self==w ? mail&7u : WATCH_OFF;
}
