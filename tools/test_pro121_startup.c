#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdarg.h>

#include <string.h>
enum { THREAD_RUNNING=1, THREAD_READY, THREAD_BLOCKED };
static struct thread {
    uint64_t identity,io_syscall,state;
    bool io_user_safe,io_gate_waiting;
} threads[]={{41,10,THREAD_READY,false,false},{42,12,THREAD_RUNNING,true,false},
             {43,13,THREAD_READY,false,true},{44,14,THREAD_BLOCKED,false,true}};
static uint64_t io_depth,io_owner,current_thread,stamp;
static struct thread *thread_at(uint64_t index) { return &threads[index]; }
static uint64_t pro121_startup_stamp(void) { return stamp+=100; }
static void console_printf(const char *fmt,...) {
    va_list args;
    va_start(args,fmt);
    for(;*fmt;fmt++) {
        if(*fmt=='%') {
            assert(*++fmt=='u');
            printf("%llu",(unsigned long long)va_arg(args,uint64_t));
        } else putchar(*fmt);
    }
    va_end(args);
}
#include "../kernel/src/arch/x86_64/pro121_startup.inc"

static uint64_t thread_capacity=4,io_gate_cursor,io_gate_pending;
static bool initialized=true,io_services_enabled=true,switching;
#include "../kernel/src/arch/x86_64/pro121_handoff.inc"

static void handoff_test(void) {
    startup=(__typeof__(startup)){.desktop=41,.original=42,.releases=1};
    stamp=0;current_thread=1;io_gate_pending=2;
    struct thread before[4];
    memcpy(before,threads,sizeof(threads));
    struct handoff_row *r=startup_handoff(false);
    assert(r && !r->eligible && r->pending==2 && r->ready==1 && r->ahead==1);
    r=startup_handoff(true);
    assert(r && r->eligible && r->ahead==1);
    r->target=3;
    io_gate_cursor=2;
    r=startup_handoff(true);
    assert(r && !r->ahead && r->ready==1);
    r->target=3;
    assert(!memcmp(before,threads,sizeof(threads)) && io_gate_pending==2 && io_gate_cursor==2);
    io_depth=1;
    assert(!startup_handoff(true)->eligible);
    io_depth=0;
    threads[2].io_gate_waiting=threads[3].io_gate_waiting=false;
    io_gate_pending=0;
    r=startup_handoff(true);
    assert(r && r->eligible && !r->ready && !r->pending);
    startup.selected=true;
    assert(!startup_handoff(true) && !handoffs.invalid);
    startup_handoff_report();
    startup.selected=false;
    for(unsigned i=0;i<HANDOFF_CAP;i++)startup_handoff(true);
    assert(handoffs.dropped==5 && handoffs.count==HANDOFF_CAP);
}

int main(int argc,char **argv) {
    if(argc>1 && !strcmp(argv[1],"handoff")) {handoff_test();return 0;}
    io_depth=2;io_owner=1;
    startup_edge(START_SELECT,0);
    assert(!stamp);
    pro121_startup_blit(1);
    pro121_startup_blit(0);
    startup_edge(START_SELECT,1);
    io_depth--;startup_edge(START_RELEASE,1);
    io_depth--;startup_edge(START_RELEASE,1);
    for(unsigned n=0;n<3;n++) {
        io_owner=2;io_depth++;startup_edge(START_ACQUIRE,2);
        io_depth--;startup_edge(START_RELEASE,2);
        if(!n && argc==1)startup_edge(START_SELECT,0);
    }
    if(argc>1) {
        for(unsigned n=0;n<100;n++) {
            io_depth++;startup_edge(START_ACQUIRE,2);
            io_depth--;startup_edge(START_RELEASE,2);
        }
        io_depth++;startup_edge(START_ACQUIRE,2);
        startup_edge(START_SELECT,0);
        assert(startup.later_acquires==101 && startup.later_releases==100);
        io_depth=0;
    }
    assert(startup.closed && !startup.invalid && startup.count==12);
    pro121_startup_blit(1);
    assert(stamp==1200);
    pro121_startup_report();
    startup=(__typeof__(startup)){0};
    pro121_startup_blit(1);
    for(unsigned n=0;n<100;n++)startup_edge(START_SELECT,0);
    assert(startup.invalid && startup.closed && startup.count==START_CAP);
}
