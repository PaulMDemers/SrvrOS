#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdarg.h>

static struct thread { uint64_t identity,io_syscall; } threads[]={{41,10},{42,12},{43,13}};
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

int main(int argc,char **argv) {
    (void)argv;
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
