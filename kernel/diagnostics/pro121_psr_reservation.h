#ifndef PRO121_PSR_RESERVATION_H
#define PRO121_PSR_RESERVATION_H
#include <stdbool.h>
#include <stdint.h>

/* One zero-initialized slot per device, never reset while in service.
 * Low bits: 0 free, 1 reserved between operations, 2 inside an operation.
 * Reserve enters directly. No waiting in an interrupted caller. A callback
 * must carry the original ticket, never reload it from a recycled session.
 * Only the entering operation may leave or finish. */
struct psr_reservation { uint64_t state; };

static inline uint64_t psr_reserve(struct psr_reservation *r) {
    uint64_t prior=__atomic_load_n(&r->state,__ATOMIC_RELAXED);
    if ((prior&3) || prior>UINT64_MAX-4) return 0;
    return __atomic_compare_exchange_n(&r->state,&prior,prior+2,false,
                                       __ATOMIC_ACQUIRE,__ATOMIC_RELAXED) ? prior+1 : 0;
}

static inline bool psr_enter(struct psr_reservation *r,uint64_t ticket) {
    return (ticket&3)==1 && __atomic_compare_exchange_n(&r->state,&ticket,ticket+1,
            false,__ATOMIC_ACQUIRE,__ATOMIC_RELAXED);
}

static inline bool psr_inside(const struct psr_reservation *r,uint64_t ticket) {
    return (ticket&3)==1 && __atomic_load_n(&r->state,__ATOMIC_ACQUIRE)==ticket+1;
}

/* Finish only after verified restoration, refusal before a request, or
 * read-only use. Otherwise keep the reservation for a recovery attempt. */
static inline bool psr_leave(struct psr_reservation *r,uint64_t ticket,bool finish) {
    uint64_t expected=ticket+1;
    return (ticket&3)==1 && ticket<=UINT64_MAX-3 &&
        __atomic_compare_exchange_n(&r->state,&expected,finish ? ticket+3 : ticket,
                                    false,__ATOMIC_RELEASE,__ATOMIC_RELAXED);
}
#endif
