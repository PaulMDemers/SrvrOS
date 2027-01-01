#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <srvros/idle_audit.h>
#define PRO112_CPU_HOST
static uint64_t now,ctl,misc,platform,delay;
static unsigned current_thread,signature,features,substates,reads,writes,hint,dispatches;
static bool timer_ok,runnable,ignore;
static bool peer_fail,restore_fail,peers_low;
bool pro112_peers_begin(bool native) { return native; }
bool pro112_peers_scale(bool lower) {
    assert(lower != peers_low);
    peers_low=lower;
    return lower ? !peer_fail : !restore_fail;
}
static uint64_t irq_save(void) { return 0; }
static void irq_restore(uint64_t flags) { assert(!flags); }
static bool timer_idle_wakeup_ready(void) { return timer_ok; }
static uint64_t timer_monotonic_us(void) { return now; }
static bool has_ready_thread_except(unsigned thread) { assert(!thread);return runnable; }
static void pc_leaf(unsigned leaf,unsigned *a,unsigned *b,unsigned *c,unsigned *d) {
    *a=*b=*c=*d=0;
    switch (leaf) {
        case 0: *a=13; *b=0x756e6547; *c=0x6c65746e; *d=0x49656e69; break;
        case 1: *a=signature; *c=features; *d=32; break;
        case 5: *a=*b=64; *c=3; *d=substates; break;
        case 6: *a=4; *c=1; break;
        case 0x80000000: *a=0x80000008; break;
        case 0x80000007: *d=256; break;
        default: assert(0);
    }
}
static uint64_t pc_read(unsigned reg) {
    reads++;
    switch (reg) {
        case 0xce: return platform;
        case 0x606: return 0xa0e03;
        case 0x1b: return 0xfee00900;
        case 0x1a0: return misc;
        case 0x199: return ctl;
        case 0xe2: return 7;
        case 0x10: case 0xe8: case 0xe7: case 0x611:
        case 0x3fc: case 0x3fd: case 0x3fe: case 0x3f8: case 0x3f9: case 0x3fa: case 0x60d: return now;
        default: assert(0);
    }
}
#define INITIAL 0x100002500ull
#define LOW 0x100000c00ull
static void pc_ratio_write(uint64_t value) {
    assert(value==((writes & 1) || peer_fail ? INITIAL : LOW)); writes++;
    if (!ignore) ctl=value;
}
static void pc_monitor(void) { assert(ctl==LOW); }
static void pc_wait(unsigned h) { hint=h; now+=delay; }
static void pc_dispatch(void) { dispatches++; }
#define console_printf printf_ignore
static void printf_ignore(const char *s,...) { assert(s); }
#include "../kernel/diagnostics/pro112_cpu.inc"
static void reset(void) {
    assert(!peers_low);
    peer_fail=restore_fail=false;
    memset(&pc112,0,sizeof pc112);
    now=100000; signature=0x40661; features=0x7ffafbff; substates=0x42120;
    timer_ok=true; runnable=ignore=false; platform=0x80838f3011900ull;
    ctl=INITIAL; misc=0x850089; delay=9000;
    hint=reads=writes=dispatches=0;
}
static void start(void) {
    reset(); pro112_cpu_arm(); pro112_cpu_dim(true);
    assert(pc112.running && pc112.count==1 && ctl==LOW && writes==1 && peers_low);
}
int main(void) {
    reset(); pro112_cpu_dim(true); assert(!pc_idle_step() && !reads && !writes);
    for (int i=0;i<7;i++) {
        reset();
        switch(i) {
            case 0: signature=0x306d4; break;
            case 1: features|=1u<<31; break;
            case 2: substates=0x22120; /* Has C6 but no C7s. */ break;
            case 3: timer_ok=false; break;
            case 4: platform=0; break;
            case 5: misc=0; break;
            case 6: ctl=0x800; break;
        }
        pro112_cpu_arm();pro112_cpu_dim(true);
        assert(pc112.fault==PC_UNSUPPORTED && !pc112.running && !writes);
        if(i<4)assert(!reads);
    }
    start();runnable=true;
    assert(pc_idle_step() && !hint && !dispatches);
    runnable=false;
    for(unsigned i=1;i<=256;i++) {
        pro112_cpu_dim(true);pro112_cpu_dim(true);
        assert(ctl==LOW && peers_low && pc112.cycles==i);
        now+=600000000;
        assert(pc_idle_step() && hint==0x32 && pc112.running && dispatches==i);
        pro112_cpu_dim(false);pro112_cpu_dim(false);
        assert(ctl==INITIAL && !peers_low && !pc112.running && !pc_idle_step());
        assert(pc112.restores==i && !pc112.fault && writes==2*i);
    }
    assert(pc112.count==PC_POINTS && pc112.waits==256);
    start();pro112_cpu_report();assert(!pc112.fault && ctl==INITIAL);
    start();timer_ok=false;assert(!pc_idle_step() && pc112.fault==PC_WAKE && ctl==INITIAL);
    start();delay=UINT64_MAX;assert(pc_idle_step() && pc112.fault==PC_CLOCK && ctl==INITIAL);
    start();delay=20001;
    assert(pc_idle_step() && pc112.fault==PC_WAKE && ctl==INITIAL && dispatches==1);
    pro112_cpu_dim(true);assert(!pc112.running && !peers_low);
    start();ignore=true;pro112_cpu_dim(false);assert(pc112.fault==PC_RESTORE);
    reset();ignore=true;pro112_cpu_arm();pro112_cpu_dim(true);
    assert(!pc_idle_step() && pc112.fault==PC_CONTROL && ctl==INITIAL);
    reset();pro112_cpu_arm();peer_fail=true;pro112_cpu_dim(true);
    assert(!pc_idle_step() && pc112.fault==PC_CONTROL && ctl==INITIAL && !peers_low);
    start();restore_fail=true;pro112_cpu_dim(false);
    assert(pc112.fault==PC_RESTORE && ctl==INITIAL && !peers_low);
    puts("Pro11,2 CPU: PASS 256 repeated dim/C7s/restores, idle wake, lifecycle and rollback");
}
