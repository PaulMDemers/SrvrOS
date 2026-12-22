/* Exercise the VM provider and reservation on host RAM. */
#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <pthread.h>
#include <stdio.h>
#define PRO121_PSR_SOURCE_VM
#include "../kernel/diagnostics/pro121_psr_vm.c"

enum { THREADS=4, ROUNDS=512 };
static struct psr_reservation slot;
static pthread_barrier_t barrier;
static uint64_t wins[THREADS];
static struct bank shared;
static struct psr_source session;

static void sync_round(void) {
    int status=pthread_barrier_wait(&barrier);
    assert(!status || status==PTHREAD_BARRIER_SERIAL_THREAD);
}
static void *contend(void *ctx) {
    for (unsigned n=0;n<ROUNDS;n++) {
        sync_round();
        uint64_t t=psr_reserve(&slot);
        *(uint64_t *)ctx=t;
        sync_round();
        unsigned occupied=0;
        for (unsigned i=0;i<THREADS;i++) if (wins[i]) {
            assert(wins[i]==4*n+1 && psr_inside(&slot,wins[i]));
            occupied++;
        }
        assert(occupied==1 && !psr_reserve(&slot));
        sync_round();
        if (t) assert(psr_leave(&slot,t,true));

        /* Contend on the complete adapter, reusing both addresses. */
        sync_round();
        bool opened=begin(&shared,&session);
        sync_round();
        assert(session.ticket==4*n+1 && shared.mask==PSR_OPEN && shared.requests==2*n+1);
        uint64_t ticket=session.ticket;
        sync_round();
        bool stopped=step(&shared,&session,ticket,true);
        *(uint64_t *)ctx=(unsigned)opened+8u*(unsigned)stopped;
        sync_round();
        unsigned total=0;
        for (unsigned i=0;i<THREADS;i++) total+=wins[i];
        assert(total==9 && !shared.owner && shared.mask==PSR_INHERITED &&
               !shared.posted && shared.drains==2*n+2 && shared.requests==shared.drains);

    }
    return NULL;
}

static void retry(void) {
    struct bank b=baseline;
    struct psr_source s={0},other={0};
    assert(begin(&b,&s));
    uint64_t t=s.ticket;
    assert(psr_enter(&b.slot,t));
    assert(!step(&b,&s,t,true) && !begin(&b,&other));
    assert(psr_leave(&b.slot,t,false));
    struct psr_source copy=s;
    assert(!step(&b,&copy,t,true));
    b.lose_reply=true;
    assert(!step(&b,&s,t,true) && b.posted==PSR_INHERITED);
    assert(!begin(&b,&other) && !psr_leave(&b.slot,t,true));
    b.lose_reply=false;
    assert(step(&b,&s,t,true) && restored(&b,&s));
    assert(begin(&b,&other) && other.ticket>t);
    assert(!step(&b,&s,t,true) && !step(&b,&s,other.ticket,true));
    ++b.epoch;
    assert(!step(&b,&other,other.ticket,true) && !begin(&b,&s));
    assert(b.owner==&other && b.mask==PSR_OPEN && b.requests==3);
}

int main(void) {
    assert(competing(false) && competing(true));
    retry();
    for (unsigned i=0;i<6;i++) assert(fault_case(i));
    for (unsigned i=0;i<5;i++) assert(adapter_fault(i));
    for (unsigned i=0;i<3;i++) for (unsigned bits=1;bits<=7;bits++)
        assert(event_case(i,bits));
    struct psr_reservation last={.state=UINT64_MAX-7};
    uint64_t t=psr_reserve(&last);
    assert(t==UINT64_MAX-6 && !psr_enter(&last,t) && !psr_leave(&last,t-4,true));
    assert(psr_leave(&last,t,true) && !psr_reserve(&last) && !psr_enter(&last,t));
    shared=baseline;
    pthread_t threads[THREADS];
    assert(!pthread_barrier_init(&barrier,NULL,THREADS));
    for (unsigned i=0;i<THREADS;i++)
        assert(!pthread_create(&threads[i],NULL,contend,&wins[i]));
    for (unsigned i=0;i<THREADS;i++) assert(!pthread_join(threads[i],NULL));
    assert(!pthread_barrier_destroy(&barrier));
    puts("PASS 512 four-way reservation, start and stop contests, exhaustion, reentry, stale restore, retry and quarantine");
}
