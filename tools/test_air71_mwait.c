/* Exercise Air7,1 staged admission with no privileged instructions. */
#include <assert.h>
#include <stdio.h>
#include <srvros/idle_audit.h>
#include "../kernel/src/air71_cpu_wake.h"
struct wake_inventory air71_inventory={15,4,true};
static uint32_t idle_topology[3][4]={{1,2,256,0},{4,4,513,0}};
static uint64_t idle_apic_start=0xfee00900,idle_config_start=0x408,idle_misc_start=8716425;
static uint32_t idle_leaf5[4]={64,64,3,0x11142120};
static bool ready,started;
static unsigned hint,attempts;
static uint64_t read_msr(unsigned n) {
    if (n==0xe2) return 0x408;
    if (n==0x1b) return idle_apic_start;
    assert(n==0x1a0);
    return idle_misc_start;
}
bool air71_backup_start(void) { return ready; }
bool air71_backup_ready(void) { return ready; }
uint64_t air71_backup_stop(void) { return 7; }
bool scheduler_mwait_test_start(uint32_t h) {
    assert(!started);
    started=true;hint=h;return true;
}
void scheduler_mwait_test_stop(struct scheduler_mwait_test *out) {
    assert(started);started=false;
    *out=(struct scheduler_mwait_test){.epoch=1,.hint=hint,.attempts=attempts,
        .returns=attempts,.hlt=32,.max_us=10000,.tick_begin=hint?500:300,
        .tick_end=hint?531:331,.tsc_ticks=hint?510000000:0};
}
#define console_printf(...) ((void)t)
#include "../kernel/src/drivers/air71_mwait.inc"
int main(void) {
    assert(!air71_idle_start(true));
    ready=true;
    assert(!air71_idle_start(false));
    idle_topology[1][1]=2;
    assert(!air71_idle_start(true));
    idle_topology[1][1]=4;
    for (unsigned i=0;i<5;i++) {
        air71_idle=(__typeof__(air71_idle)){0};
        ready=true;attempts=32;
        assert(air71_idle_start(true));
        air71_idle_sample(2000000);assert(!started);
        air71_idle_sample(3000000);assert(started && hint==0);
        if (i==1) ready=false;
        if (i==2) attempts=31;
        if (i==3) air71_idle_end();
        air71_idle_sample(5000000);
        if (i==0 || i==4) assert(started && hint==16);
        else assert(!started && hint==0);
        if (i==4) attempts=31;
        air71_idle_sample(7000000);
        assert(!started && !air71_idle.active && air71_idle.edges==7);
        assert((!air71_idle.fault)==(i==0));
        air71_idle_report();
    }
    puts("PASS staged CPU0 C1/C3, topology, backup loss, incomplete waits and early stop");
}
