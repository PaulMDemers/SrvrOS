/* Run the private desktop sampler against a read-only register fixture. */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <srvros/intel_gt_access.h>

enum { DESK_GTT=14, DESK_MAPS=22 };
static uint32_t desk_pages[22]={[20]=0x130000,[21]=0x138000};
static struct pci_device { uint32_t base; } pci={0xc0000000};
static struct { bool active,bound; } desk={true,true};
static struct {
    bool registered;
    struct {struct {struct pci_device *gpu;} common;} adapter;
} air_display={true,{{&pci}}};
static struct {uint32_t mmio_base;} result={0xc0000000};
static struct {unsigned verified;} air_idle={31};
static bool air72_idle_installed=true;
static bool live=true,write,alias=true,held;
static uint64_t now;
static uint32_t ack,counter;
static unsigned reads,lines;
struct service_window { bool locked; };
static struct service_window service_window_begin(void) {
    assert(!held);held=true;return (struct service_window){true};
}
static void service_window_end(struct service_window s) {assert(held && s.locked);held=false;}
static bool desk_guard(void) {assert(held);return live;}
static bool desk_writable(unsigned i) {assert(i==20 || i==21);return write;}
static bool desk_alias(unsigned i) {assert(i==20 || i==21);return alias;}
static uint32_t pci_read_config16(const struct pci_device *dev,unsigned offset) {
    assert(dev==&pci && offset==4);return 7;
}
static uint32_t pci_read_config32(const struct pci_device *dev,unsigned offset) {
    assert(dev==&pci && (offset==0x10 || offset==0x14));return offset==0x10?dev->base:0;
}
static uint64_t desk_clock(void) {return ++now;}
static volatile uint32_t *desk_reg(unsigned page,unsigned offset) {
    assert(held && live && !write && alias && air72_idle_installed);
    reads++;
    if(page==20){assert(offset==0x130044);return &ack;}
    assert(page==21 && offset==0x138108 && !ack);
    return &counter;
}
static void console_printf(const char *format,...) {assert(format && !held);lines++;}
#include "../kernel/src/drivers/intel_air72_rc6.inc"

int main(void) {
    assert(!intel_air72_rc6_edge(1,false));
    for(unsigned n=0;n<7;n++) {
        air72_idle_installed=n!=0;live=n!=1;write=n==2;alias=n!=3;
        pci.base=n==4?0:result.mmio_base;desk.active=n!=5;desk.bound=n!=6;
        assert(!intel_air72_rc6_edge(0,false) && !held && !rc6_count && !reads);
    }
    desk.bound=true;ack=1;
    assert(!intel_air72_rc6_edge(0,false) && !held && reads==1);
    ack=0;counter=UINT32_MAX;
    assert(!intel_air72_rc6_edge(0,false) && !held && reads==3);
    for(unsigned n=0;n<8;n++) {
        counter=12+n;
        assert(intel_air72_rc6_edge(n/2,n%2) && !held);
        assert(!intel_air72_rc6_edge(n/2,n%2));
        assert(rc6_edges[n].counter==counter);
    }
    assert(!intel_air72_rc6_edge(4,false) && reads==19);
    intel_air72_rc6_report();
    assert(lines==9);
    puts("air72-rc6: PASS guarded samples, aliases, display state, ACK and invalid counters");
}
