#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <srvros/idle_audit.h>
#include "../kernel/src/arch/x86_64/lapic.h"
#define SRVROS_AIR72_IDLE
#define SRVROS_AIR72_IDLE_HOST
static bool switching,s3_parked,mwait_active,idle_audit_active,ready,arrives,live=true;
static uint64_t idle_thread=1,current_thread=1,thread_capacity=3,io_depth;
static uint64_t now,ticks,delay=9800,waits,lines,bits=2;
static uint64_t irq_save(void) {return 1;}
static void irq_restore(uint64_t flags) {assert(flags==1);}
static bool timer_idle_wakeup_ready(void) {return live;}
static uint64_t timer_monotonic_us(void) {return now;}
static uint64_t timer_ticks(void) {return ticks;}
static bool has_ready_thread_except(uint64_t i) {assert(i==1);return ready;}
static void test_monitor(void) {ready=arrives;}
static void test_wait(void) {now+=delay;waits++;}
static void test_dispatch(void) {if(bits==2)ticks++;}
bool lapic_vector_snapshot(uint8_t v,struct lapic_vector_state *s) {
    assert(v==32);s->bits=bits;return true;
}
static void console_printf(const char *format,...) {assert(format);lines++;}
#include "../kernel/src/air72_idle.inc"

int main(void) {
    assert(!boot_idle_step());
    for(unsigned i=0;i<4;i++) {
        bool deep=i==1 || i==2;
        assert(air72_idle_edge(i,false));
        if(deep) {
            io_depth=1;
            assert(!boot_idle_step());
            io_depth=0;
            arrives=true;
            uint64_t before=waits;
            assert(boot_idle_step() && waits==before);
            arrives=false;
        }
        for(unsigned j=0;j<2500;j++)assert(boot_idle_step()==deep);
        assert(air72_idle_edge(i,true));
        assert(!boot_idle_step());
    }
    air72_idle_report();
    assert(lines==4 && waits==5000);
    for(unsigned fault=0;fault<9;fault++) {
        boot_idle=(__typeof__(boot_idle)){.phase=1};
        live=true;bits=2;delay=9800;
        assert(air72_idle_edge(1,false));
        switch(fault) {
        case 0: live=false;break;
        case 1: delay=20001;break;
        case 2: bits=1;break;
        case 3: now+=40000001;break;
        case 4: air72_idle_cancel();break;
        case 5: assert(!air72_idle_edge(2,false));break;
        case 6: assert(boot_idle_step());ticks--;break;
        case 7: boot_idle.rows[1].attempts=8192;break;
        case 8: assert(!air72_idle_edge(1,true));break;
        }
        (void)boot_idle_step();
        assert(boot_idle.failed && !boot_idle.active && !boot_idle_step());
    }
    puts("air72-idle: PASS HLT, timer wake, ready race, I/O and fault fallback");
}
