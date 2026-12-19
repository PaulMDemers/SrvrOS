#include <assert.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
enum { SYS_OPEN=3, SYS_OPEN_MODE=33, THREAD_READY=1, THREAD_RUNNING=2 };
static struct thread {
    uint64_t identity,io_syscall,order_open_at,state;
} threads[]={{11,109,0,THREAD_RUNNING},{12,33,200,THREAD_READY}};
static struct thread *thread_at(uint64_t i) { return &threads[i]; }
static uint64_t stamp,io_depth,current_thread;
static uint64_t pro121_startup_stamp(void) { return stamp+=100; }
static struct { uint64_t desktop; } startup={11};
static uint64_t startup_role(uint64_t id) { return id==11?1:2; }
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
#include "../kernel/src/arch/x86_64/pro121_order.inc"

int main(void) {
    assert(!pro121_order_bulk(1,512) && !stamp);
    assert(!workspace_path("/worker") && !workspace_path("/wor") && workspace_path("/work"));
    pro121_order_start();
    pro121_order_claim();
    current_thread=1;io_depth=6;stamp=200;
    threads[0].state=THREAD_READY;
    pro121_open_request("/work/private");
    unsigned token=pro121_order_bulk(1,512);
    pro121_order_done(token);
    pro121_order_open("/work/private");
    token=pro121_order_bulk(0,31);
    stamp+=300;
    pro121_order_done(token);
    pro121_open_return(0);
    pro121_order_finish();
    assert(!pro121_order_bulk(0,31));
    order_report();
    pro121_order_start();
    for(unsigned i=0;i<100;i++) {
        pro121_order_open("/work/next");
        pro121_order_done(pro121_order_bulk(1,13));
    }
    assert(order.workspace.resolved==600 && order.opens==ORDER_OPENS && order.bulks==ORDER_BULKS);
}
