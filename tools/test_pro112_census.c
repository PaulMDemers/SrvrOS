#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "../kernel/diagnostics/pro112_census.c"

static struct pci_device devs[23];
static uint32_t cfg[23][64];
static unsigned reads, fail, modify, tick;
static uint64_t now;
static bool emit;

void console_printf(const char *fmt, ...) {
    if (!emit) return;
    va_list ap;
    va_start(ap, fmt);
    for (; *fmt; ++fmt) {
        if (*fmt == '%') {
            assert(*++fmt == 'u');
            printf("%llu", (unsigned long long)va_arg(ap, uint64_t));
        } else putchar(*fmt);
    }
    va_end(ap);
}

uint64_t pci_device_count(void) { return 23; }
const struct pci_device *pci_device_at(uint64_t i) { assert(i < 23); return devs+i; }
bool timer_reference_ready(void) { return true; }
uint64_t timer_monotonic_us(void) { return now += tick; }

bool pro112_census_read(const struct pci_device *d, unsigned off, uint32_t *out) {
    unsigned n = d-devs;
    assert(n < 23 && n != 2 && !(off & 3) && off <= 0xfc);
    assert(!off || off == 4 || off == 12 || off == 0x34 || off == 0x3c || off >= 0x40 ||
           (off == 0x18 && d->header_type == 1));
    if (++reads == fail) return false;
    *out = cfg[n][off/4];
    if (reads == modify) *out ^= 4;
    return true;
}

static void setup(void) {
    memset(cfg, 0, sizeof cfg);
    devs[2] = (struct pci_device){.device=2, .vendor_id=0x8086, .device_id=0x0d26};
    for (unsigned i=0; i<COUNT; ++i) {
        unsigned n=i+(i>=2);
        const struct peer *p=&peers[i];
        devs[n]=(struct pci_device){.bus=p->rid>>8, .device=(p->rid>>3)&31, .function=p->rid&7,
            .vendor_id=p->id, .device_id=p->id>>16, .header_type=p->bridge, .interrupt_pin=p->pin};
        uint32_t *c=cfg[n];
        c[0]=p->id;
        c[1]=(p->first ? 1u<<20 : 0) | (p->bridge ? 7 : 6);
        c[3]=p->bridge<<16;
        c[15]=p->pin<<8;
        if (p->bridge) {
            unsigned sec = p->rid==8 ? 5 : p->rid==0xe0 ? 1 : p->rid<0x100 ? p->rid-0xe0 :
                           p->rid==0x500 ? 6 : 7+devs[n].device;
            c[6]=devs[n].bus | sec<<8 | (p->rid==8 || p->rid==0x500 ? 155 : sec)<<16;
        }
        if (p->first) {
            c[13]=p->first;
            c[p->first/4]=0x9005;
            c[0x90/4]=0xa010;
            c[0xa0/4]=0x11;
        }
    }
    reads=fail=modify=next_phase=0;
    now=95000;
    tick=1;
}

static void refused(void) {
    assert(!pro112_census(0));
    unsigned seen=reads;
    assert(!pro112_census(0) && !pro112_census(1) && !pro112_census(2) && reads==seen);
}

int main(int argc, char **argv) {
    setup();
    emit=argc==2 && !strcmp(argv[1],"--fixture");
    assert(pro112_census(0));
    unsigned count=reads;
    now=350000;
    assert(pro112_census(1));
    now=3400000;
    cfg[4][1] |= 1<<10;
    cfg[4][0x70/4] |= 1<<16;
    cfg[4][0x98/4] |= 1<<21;
    cfg[22][0xa0/4] |= 1u<<31;
    assert(pro112_census(2));
    if (emit) return 0;
    assert(!pro112_census(2));
    for (unsigned i=1; i<=count; ++i) {
        setup();
        fail=i;
        refused();
        assert(reads==i);
    }
    setup(); modify=count-9; refused(); /* second command on the first peer */
    setup(); devs[2].device_id++; refused(); assert(!reads);
    setup(); devs[22].interrupt_pin++; refused(); assert(!reads);
    setup(); cfg[0][0]++; refused();
    setup(); cfg[0][13]++; refused();
    setup(); cfg[0][1]^=1u<<20; refused();
    setup(); cfg[1][6]=0; refused();
    setup(); cfg[0][0x90/4]=0x9005; refused();
    setup(); cfg[0][0x90/4]=0xe010; refused();
    setup(); cfg[0][0x90/4]=0x9810; refused();
    setup(); cfg[0][0x90/4]=0x3810; refused();
    setup(); cfg[0][0x90/4]=0xa110; refused();
    setup(); cfg[0][0x90/4]=0xfc11; cfg[0][63]=0x10; refused();
    setup(); cfg[0][0x90/4]=0xff; refused();
    setup(); tick=3000; refused();
    setup(); tick=0; refused();
    setup(); assert(!pro112_census(1)); refused();
    printf("PASS PCI census, all %u load failures and no retry\n",count);
}
