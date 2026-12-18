/* Optional real-object ABI check. No device files, interrupts or real PCI. */
#include "../kernel/diagnostics/bcm4360_sta.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

extern uint8_t wf_chspec_ctlchan(uint16_t spec);

static unsigned absent(unsigned offset) { return UINT32_MAX; }
static bool reject(unsigned offset,unsigned value) { return false; }
static bool delay(uint64_t us) { return true; }
static uint64_t now(void) { static uint64_t t;return t+=50; }
static _Alignas(4096) uint8_t pool[4194304],ram[2097152],regs[32768];

int main(void) {
    const struct sta_bus ops={
        .regs=regs,.ram=ram,.base=0xc1200000,.ram_base=0xc1000000,
        .pool=pool,.physical=0x1000000,.capacity=sizeof pool,
        .read=absent,.write=reject,.now=now,.delay=delay
    };
    memset(regs,255,sizeof regs);
    memset(ram,255,sizeof ram);
    /* Only the local host-test copy exports this private table. */
    extern const uint8_t prio2fifo[8];
    for(unsigned i=0;i<8;i++)assert(sta_tid_queue(i)==prio2fifo[i]);
    assert(sta_tid_queue(8)>=4 && sta_tid_queue(UINT32_MAX)>=4);
    puts("PASS eight local STA priority to FIFO mappings");
    /* Compare against the exact local STA channel decoder. */
    const uint16_t layouts[]={0xd0a1,0xd99f,0xe39b};
    for(unsigned i=0;i<3;i++) {
        assert(wf_chspec_ctlchan(layouts[i])==161);
        assert(sta_home_width(layouts[i])==(20u<<i));
    }
    for(unsigned i=0;i<4;i++) {
        uint16_t spec=0xe09b+(i<<8);
        assert(wf_chspec_ctlchan(spec)==149+4*i);
        assert(!!sta_home_width(spec)==(i==3));
    }
    puts("PASS local STA primary 161 at 20, 40 and 80 MHz and all four center 155 sidebands");
    assert(sta_matches(0x14e4,0x43a0));
    assert(!sta_matches(0x14e4,0x43ba) && !sta_matches(0x14e4,0x4331));
    struct sta_result r={0};
    assert(!sta_attach(&ops,&r));
    assert(!r.attached && !r.queried && r.error && r.peak && !r.allocated && !r.timers && !r.writes);
    printf("PASS STA matched BCM4360 and retired after missing device, error=%u peak=%u\n",r.error,r.peak);
}
