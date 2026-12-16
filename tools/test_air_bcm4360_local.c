/* Optional real-object ABI check. No device files, interrupts or real PCI. */
#include "../kernel/diagnostics/bcm4360_sta.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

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
    assert(sta_matches(0x14e4,0x43a0));
    assert(!sta_matches(0x14e4,0x43ba) && !sta_matches(0x14e4,0x4331));
    struct sta_result r={0};
    assert(!sta_attach(&ops,&r));
    assert(!r.attached && !r.queried && r.error && r.peak && !r.allocated && !r.timers && !r.writes);
    printf("PASS STA matched BCM4360 and retired after missing device, error=%u peak=%u\n",r.error,r.peak);
}
