/* Private, single-CPU diagnostic kernel only. IRQ0 may interrupt the STA
 * startup or receive call, but must not switch tasks while it owns the BARs. Return
 * through the normal ISR epilogue before abandoning a timed-out call. */
#include "bcm4360_sta.h"
#include "../src/arch/x86_64/isr_frame.h"
#include "../src/arch/x86_64/irq.h"

extern const char __bcm4360_start[],__bcm4360_end[],__bcm4360_test_start[],__bcm4360_test_end[];
extern void __real_isr_dispatch(struct isr_frame *);

static void *continuation[5];
static volatile unsigned ticks, limit;
static volatile uintptr_t first, last, stopped_at;

static __attribute__((used,noreturn)) void leave_call(void) {
    __builtin_longjmp(continuation,1);
}

/* This is an iret destination, not a C call. The interrupted stack may
 * have either alignment and has no return address for this trampoline. */
static __attribute__((naked,noreturn)) void timeout_return(void) {
    __asm__ volatile("cld; andq $-16,%rsp; call leave_call; ud2");
}

void __wrap_isr_dispatch(struct isr_frame *f) {
    if(!limit || f->vector!=IRQ_VECTOR_BASE || f->cs!=8) {
        __real_isr_dispatch(f);
        return;
    }
    irq_dispatch(f->vector); /* normal timekeeping and EOI */
    ticks++;
    /* Never escape from a kernel service, from another IRQ, or from a
     * critical section. Let the platform budget handle callback loops. */
    if(ticks<limit || !(f->rflags&512) || f->rip<first || f->rip>=last)return;
    stopped_at=f->rip-first;
    f->rflags&=~(uint64_t)512;
    f->rip=(uintptr_t)timeout_return;
}

void bcm4360_watch_stop(void) {
    __asm__ volatile("cli" ::: "memory");
    limit=0;
}

static bool guarded(int (*fn)(void *),void *context,int *rc,bool test) {
    uintptr_t flags;
    __asm__ volatile("pushfq; popq %0":"=r"(flags));
    if((flags&512) || limit)return false;
    first=(uintptr_t)(test?__bcm4360_test_start:__bcm4360_start);
    last=(uintptr_t)(test?__bcm4360_test_end:__bcm4360_end);
    if(first>=last)return false;
    ticks=0;
    stopped_at=UINTPTR_MAX;
    if(__builtin_setjmp(continuation)) {
        bcm4360_watch_stop();
        return false;
    }
    limit=test?3:300;
    __asm__ volatile("sti" ::: "memory");
    *rc=fn(context);
    bcm4360_watch_stop();
    return true;
}

static __attribute__((section(".text.bcm4360_test"),noinline)) int spin(void *unused) {
    /* Bound the negative test even if IRQ0 or the wrapper is missing. */
    for(unsigned i=0;i<50000000;i++)__asm__ volatile("pause");
    return -1;
}
static __attribute__((noinline)) int completed(void *ctx) {
    /* The same deadline must leave code outside the test section alone. */
    if(ctx)for(unsigned i=0;i<50000000 && ticks<4;i++)__asm__ volatile("pause");
    return 17;
}

bool bcm4360_watch_test(void) {
    int rc=0;
    if(!guarded(completed,&rc,&rc,true) || ticks<4 || rc!=17 || limit)return false;
    if(guarded(spin,NULL,&rc,true) || ticks<3 || stopped_at==UINTPTR_MAX || limit)return false;
    return guarded(completed,NULL,&rc,true) && rc==17 && !limit &&
        (uintptr_t)__bcm4360_start<(uintptr_t)__bcm4360_end;
}

bool bcm4360_watch_run(int (*fn)(void *),void *ctx,int *rc,struct sta_result *r) {
    uintptr_t target=(uintptr_t)fn;
    if(fn==bcm4360_timer_service) {
        const struct sta_timer_call *call=ctx;
        if(!call)return false;
        target=(uintptr_t)call->fn;
    }
    if(fn!=bcm4360_rx_service && fn!=bcm4360_scan_service &&
       (target<(uintptr_t)__bcm4360_start || target>=(uintptr_t)__bcm4360_end))return false;
    bool ok=guarded(fn,ctx,rc,false);
    if(fn==bcm4360_rx_service || fn==bcm4360_timer_service || fn==bcm4360_scan_service)r->service_ticks+=ticks;
    else r->irq_ticks=ticks;
    if(!ok && stopped_at!=UINTPTR_MAX)r->irq_offset=stopped_at;
    return ok;
}
