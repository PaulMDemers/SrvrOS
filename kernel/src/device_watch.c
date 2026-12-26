#include <srvros/device_watch.h>

_Static_assert(__atomic_always_lock_free(8,0),"watch needs lock-free 64-bit atomics");
enum { STATE_MASK=7, STEP=8 };

static uint64_t read_mail(const struct device_watch *w) {
    return __atomic_load_n(&w->mailbox,__ATOMIC_ACQUIRE);
}

bool device_watch_start(struct device_watch *w,struct watch_target target,uint64_t now,
                        uint64_t gap,uint64_t limit,
                        bool (*block)(void *),void *ctx) {
    if (!w || !target.generation || !now || !gap || limit<gap || !block || !ctx ||
        read_mail(w) || device_watch_failed(w)) return false;
    w->self=w;
    w->target=target;
    w->block=block;
    w->ctx=ctx;
    w->start=w->last=w->advanced=now;
    w->gap=gap;
    w->limit=limit;
    w->seen=WATCH_LIVE;
    __atomic_store_n(&w->mailbox,WATCH_LIVE,__ATOMIC_RELEASE);
    return true;
}

static bool publish(struct device_watch *w,uint64_t step) {
    if (!w) return false;
    uint64_t old=read_mail(w);
    if ((old&STATE_MASK)!=WATCH_LIVE || w->self!=w || device_watch_failed(w) || old>UINT64_MAX-step) return false;
    return __atomic_compare_exchange_n(&w->mailbox,&old,old+step,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);
}

bool device_watch_progress(struct device_watch *w) { return publish(w,STEP); }
bool device_watch_close(struct device_watch *w) { return publish(w,WATCH_CLOSING-WATCH_LIVE); }

enum watch_state device_watch_poll(struct device_watch *w,uint64_t now) {
    if (!w) return WATCH_OFF;
    uint64_t mail=read_mail(w);
    enum watch_state state=mail&STATE_MASK;
    if (mail && w->self!=w) return WATCH_OFF;
    if (mail && device_watch_failed(w)) return device_watch_state(w);
    if (state!=WATCH_LIVE && state!=WATCH_CLOSING && state!=WATCH_STOPPING) return state;
    /* A late pulse cannot resurrect the operation. Only this supervisor
     * can write a terminal state. An in-flight producer CAS loses to it. */
    if (state==WATCH_STOPPING || now<w->last || now-w->advanced>=w->gap || now-w->start>=w->limit) {
        __atomic_exchange_n(&w->mailbox,WATCH_TRIPPING,__ATOMIC_ACQ_REL);
        state=w->block(w->ctx) ? WATCH_BLOCKED : WATCH_UNCERTAIN;
        __atomic_store_n(&w->mailbox,state,__ATOMIC_RELEASE);
        return state;
    }
    w->last=now;
    if (state==WATCH_CLOSING) {
        __atomic_store_n(&w->mailbox,WATCH_DONE,__ATOMIC_RELEASE);
        return WATCH_DONE;
    }
    if (mail!=w->seen) {
        w->advanced=now;
        w->seen=mail;
    }
    return WATCH_LIVE;
}
