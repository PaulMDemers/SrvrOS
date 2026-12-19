/* Simulate secondary replies through the real BSP protocol. No AP launch,
 * MONITOR, MWAIT, reference hardware or counter accesses in this test. */
#define PRO121_CPU_FIXTURE
#define PRO121_PEER_C3
#define SRVROS_AP_PROBE
#include "../kernel/diagnostics/pro121_cpu.c"
#include <assert.h>
#include <stdio.h>
#include <string.h>

enum scenario { NORMAL, MISSING, EARLY, FAULT, FUTURE, LOST_ACK, LATE, FROZEN };
static enum scenario test;
static uint64_t now;

uint64_t timer_monotonic_us(void) {
    if (test!=FROZEN) now+=10;
    for (unsigned i=0;i<3;i++) {
        struct slot *s=&slots[i];
        uint64_t cmd=get(&s->command);
        if (cmd>=257 && cmd<=288) {
            uint64_t seq=cmd-256;
            if (i==1 && seq==5) {
                if (test==MISSING) continue;
                if (test==EARLY) s->early=seq;
                if (test==FAULT) s->fault=1;
                if (test==FUTURE) seq++;
                if (test==LATE) now+=20001;
            }
            s->armed=seq;
        } else if (cmd>=513 && cmd<=544) {
            s->done=s->deep_count=cmd-512;
            if (test!=LOST_ACK || cmd!=517 || i!=1) s->ack=cmd;
        }
    }
    return now;
}

int main(void) {
    for (test=NORMAL;test<=FROZEN;test++) {
        memset(slots,0,sizeof(slots));
        coord_rounds=coord_fault=0;
        coord_epoch=now=0;
        for (unsigned i=0;i<3;i++) {
            slots[i].state=1;
            slots[i].ack=slots[i].command=rounds[i+1]=32;
        }
        bool success=peer_run();
        assert(success==(test==NORMAL));
        assert(coord_rounds==(test==NORMAL?32:test==FROZEN?0:4));
        if (!success) {
            assert(coord_fault);
            for (unsigned i=0;i<3;i++) assert(slots[i].command==AP_PROBE_STOP);
        }
    }
    puts("Pro C3 protocol PASS: complete, missing, early, fault, future, lost ack, late, frozen");
}
