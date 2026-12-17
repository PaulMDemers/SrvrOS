/* Exercise the exact Pro PCI sampler without any hardware access. */
#include <assert.h>
#include <stdio.h>
#include <stdarg.h>
#include <srvros/pci.h>
enum {P_COUNT=16};
struct p121_wake {bool released; unsigned routes,retired,maps; struct {bool pinned;} lease; void *g;};
static bool p121_irq_off(void){return true;}
static bool p121_gt_guard(void *g){return g!=NULL;}
static uint64_t tick=100;
static uint64_t now(void *p){(void)p;return ++tick;}
static void console_printf(const char *s,...) {
    va_list args;
    va_start(args,s);
    for(;*s;s++) {
        if(*s!='%')putchar(*s);
        else {assert(*++s=='u');printf("%llu",(unsigned long long)va_arg(args,uint64_t));}
    }
    va_end(args);
}
#include "../kernel/src/drivers/pro121_peers.inc"
static struct pci_device devices[P121_PEERS];
static uint32_t words[P121_PEERS][64];
uint64_t pci_device_count(void){return P121_PEERS;}
const struct pci_device *pci_device_at(uint64_t i){return &devices[i];}
uint32_t pci_read_config32(const struct pci_device *d,uint8_t off) {
    assert(!(off&3));
    return words[d-devices][off/4];
}
uint16_t pci_read_config16(const struct pci_device *d,uint8_t off) {
    return pci_read_config32(d,off&~3u)>>((off&3)*8);
}
uint8_t pci_read_config8(const struct pci_device *d,uint8_t off) {
    return pci_read_config32(d,off&~3u)>>((off&3)*8);
}
int main(void) {
    const unsigned ids[]={0x157014e4,0,0x020200,0x9b0500,0x6b0605,0x070706,
                          0x013f106b,0x9ce08086,0x9ce68086,0x72708086,0x72708086,0x72708086};
    for(unsigned i=0;i<P121_PEERS;i++) {
        struct p121_peer_id input;
        assert(scanf("%x%x%x%x",&input.rid,&input.id,&input.revision,&input.header)==4);
        const struct p121_peer_id *p=&input;
        devices[i]=(struct pci_device){.bus=p->rid>>8,.device=(p->rid>>3)&31,.function=p->rid&7};
        uint32_t *v=words[i];
        v[0]=p->id; v[1]=6; v[2]=p->revision; v[3]=p->header<<16;
        v[(p->header&1)?6:11]=ids[i];
    }
    uint32_t *v=words[0];
    v[1]|=1<<20;v[13]=0x40;v[16]=0x014801;v[18]=0x026010;v[24]=0x017005;v[28]=0x40000011;
    struct p121_wake w={true,3,16,16,{false},devices};
    struct p121_peer_pass s={0};
    w.lease.pinned=true;
    p121_peer_sample(&w,&s);assert(!s.begin);
    w.lease.pinned=false;
    p121_peer_sample(&w,&s);
    assert(s.rows[0].valid && !s.rows[0].power && !s.rows[0].pending && s.rows[0].msi==1 &&
           !s.rows[0].msix && s.rows[0].masked && s.rows[1].pending==2 && s.rows[1].power==4);
    p121_peer_report(&s,0);
    tick=200;v[20]=1u<<21;v[17]=3;
    p121_peer_sample(&w,&s);
    assert(s.rows[0].valid && s.rows[0].pending==1 && s.rows[0].power==3);
    p121_peer_report(&s,1);
    const unsigned bad[]={0x014001,0x014401,0x01ff01,0x014301,0xffffffff,0x014801};
    for(unsigned i=0;i<sizeof(bad)/sizeof(*bad);i++) {
        v[16]=bad[i];
        if(i==5)v[17]=0xffff;
        assert(!p121_peer_read(devices,p121_peers,s.rows));
    }
    v[0]^=1;
    assert(!p121_peer_read(devices,p121_peers,s.rows));
}
