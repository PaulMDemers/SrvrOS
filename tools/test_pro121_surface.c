#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <srvros/syscall_numbers.h>

static struct thread {
    uint64_t identity,io_syscall;
    unsigned surface_token,combined_frame;
} desktop;
static struct thread *thread_at(uint64_t i) {assert(i==1);return &desktop;}
static struct {uint64_t active,claim,slot,identity;} order;
static uint64_t current_thread=1, io_depth, io_owner,stamp;
static bool reference;
static bool timer_reference_ready(void) {return reference;}
static uint64_t timer_monotonic_us(void) {return 100;}
static uint64_t pro121_startup_stamp(void) {return ++stamp;}
static void console_printf(const char *fmt,...) {(void)fmt;}
struct pro121_slice {uint64_t active,since,checks,yields,minimum,maximum;};
#include "../kernel/src/arch/x86_64/pro121_surface.inc"

int main(void) {
    for(unsigned i=0;i<10;i++) {
        order.active=i!=1;order.claim=i!=2;order.slot=i==3?0:1;order.identity=77;
        desktop.identity=i==4?99:77;
        desktop.io_syscall=i==5?SYS_GUI_SURFACE_BLIT:SYS_GUI_SURFACE_COPY;
        io_depth=i==6?2:1;io_owner=i==7?0:1;reference=i!=8;
        unsigned token=pro121_surface_begin(i!=7 && i!=9);
        assert((token!=0)==(i!=1));
        struct pro121_slice *slice=surface_checkpoint(&desktop);
        assert((slice!=NULL)==(i==0));
        if(slice)assert(slice->since==100);
        pro121_surface_end(token,0);
        assert(!desktop.surface_token && !surface_checkpoint(&desktop));
    }
    assert(!surface_audit.invalid);
    unsigned token=pro121_surface_begin(1);
    io_owner=0;
    assert(!surface_checkpoint(&desktop) && surface_audit.invalid==1);
    io_owner=1;
    pro121_surface_end(token,-1);
    assert(surface_audit.rows[token-1].failed && !desktop.surface_token);
    surface_audit.count=SURFACE_CAP;
    assert(!pro121_surface_begin(1) && surface_audit.invalid==2);
    surface_report();
    puts("surface diagnostic scope: PASS");
}
