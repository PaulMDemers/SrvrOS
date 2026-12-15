/* Host-only model. The hardware client runs once per kernel boot. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../kernel/diagnostics/bcm4360_sta.c"
#define SRVROS_BCM4360_MODEL
#include "../kernel/diagnostics/air_bcm4360.c"

static _Alignas(4096) uint8_t memory[ARENA*4096],bars[PAGES*4096];
static struct pci_device dev={.bus=3,.vendor_id=0x14e4,.device_id=0x43a0,.revision=3,
    .class_code=2,.subclass=0x80,.bar={REG|4,0,RAM|4,0}};
static uint32_t cfg[64];
static unsigned maps, frees, calls, detaches, writes, delays;
static const char *scenario;
#define IS(name) (!strcmp(scenario,name))
bool display_profile_is_air72_board(void) { return !IS("profile"); }
uint64_t pci_device_count(void) { return 1; }
const struct pci_device *pci_device_at(uint64_t i) { assert(!i);return &dev; }
uint32_t pci_read_config32(const struct pci_device *p,uint8_t off) { assert(p==&dev);return cfg[off/4]; }
uint16_t pci_read_config16(const struct pci_device *p,uint8_t off) { return cfg[off/4]>>(8*(off&3)); }
uint8_t pci_read_config8(const struct pci_device *p,uint8_t off) { return cfg[off/4]>>(8*(off&3)); }
void pci_write_config16(const struct pci_device *p,uint8_t off,uint16_t v) {
    assert(p==&dev && off==4 && !(v&MASTER));
    cfg[1]=(cfg[1]&0xffff0000)|v;writes++;
}
void pci_write_config32(const struct pci_device *p,uint8_t off,uint32_t v) {
    assert(p==&dev && off==WINDOW && !(cfg[1]&MASTER));
    if(IS("restore") && calls && v==COMMON+4096)return;
    cfg[off/4]=v;writes++;
}
bool timer_reference_ready(void) { return true; }
uint64_t timer_monotonic_us(void) { return 0; }
bool timer_delay_us(uint64_t n) { assert(n==10);delays++;return true; }
uint64_t vmm_kernel_address_space(void) { return 1; }
bool vmm_diagnostic_sole_kernel_root(uint64_t root) { return root==1; }
bool vmm_virt_to_phys_in_space(uint64_t root,uint64_t va,uint64_t *pa) { return false; }
bool vmm_map_page_in_space(uint64_t root,uint64_t va,uint64_t pa,uint64_t flags) {
    assert(va==aperture+4096*maps && pa==RAM+4096*maps && !(cfg[1]&MASTER));
    if(IS("partial") && maps==17)return false;
    maps++;return true;
}
bool vmm_unmap_page_in_space(uint64_t root,uint64_t va,uint64_t *pa) {
    assert(maps && va==aperture+(maps-1)*4096);
    *pa=RAM+(--maps)*4096;return true;
}
uint64_t pmm_alloc_frames_tagged(uint64_t n,enum pmm_frame_tag tag) {
    assert(n==ARENA && tag==PMM_FRAME_DMA);
    return 0x1000000;
}
void *pmm_phys_to_virt(uint64_t pa) { return memory; }
void pmm_free_frame_range(uint64_t pa,uint64_t count) { assert(!(cfg[1]&MASTER));frees++; }
void console_printf(const char *fmt,...) {}
void console_write(const char *text) {}
bool console_sync(void) { return true; }
bool wlc_chipmatch(uint16_t vendor,uint16_t device) { return vendor==0x14e4 && device==0x43a0; }

void *wlc_attach(void *wl,uint16_t vendor,uint16_t id,unsigned u,bool pio,void *os,
                 void *regs,unsigned type,void *arg,unsigned *err) {
    calls++;
    assert(vendor==0x14e4 && id==0x43a0 && !pio && type==1 && !(cfg[1]&MASTER));
    assert(regs==bars+(REG-RAM) && maps==PAGES);
    assert(osl_readl(regs)==0x13934360);
    osl_pci_write_config(os,WINDOW,4,COMMON);
    assert(cfg[WINDOW/4]==COMMON);
    unsigned n;
    unsigned long pa;
    void *dma=osl_dma_alloc_consistent(os,4096,13,&n,&pa);
    assert(dma && n==4096 && !(pa&8191));
    osl_dma_free_consistent(os,dma,n,pa);
    struct packet *p=osl_pktget(os,256);
    assert(p && osl_pktpull(os,p,16) && osl_pktpush(os,p,16) && osl_pktlen(os,p)==256);
    osl_pktfree(os,p,false);
    struct sta_timer *t=wl_init_timer(wl,NULL,NULL,"model");
    wl_add_timer(wl,t,1,0);wl_free_timer(wl,t);
    char name[12];
    assert(osl_snprintf(name,sizeof name,"pci/%d/%02x",3,1)==8 && !strcmp(name,"pci/3/01"));
    if(IS("master"))osl_pci_write_config(os,4,4,6);
    if(IS("overflow"))assert(!osl_malloc(os,UINT32_MAX));
    if(IS("leak"))assert(osl_malloc(os,19));
    if(IS("failure")) { *err=9;return NULL; }
    return wl;
}
void *wlc_wlcif_get_by_index(void *core,unsigned i) { return core; }
int wlc_ioctl(void *core,int cmd,void *data,int n,void *iface) {
    assert(cmd==98 && n==68 && iface==core);
    *(struct sta_revision *)data=(struct sta_revision){.vendor=0x14e4,.device=0x43a0,
        .chip=IS("wrong")?0x4331:0x4360,.bus=1};
    return 0;
}
unsigned wlc_detach(void *core) { detaches++;return IS("pending"); }

int main(int argc,char **argv) {
    assert(argc==2);scenario=argv[1];
    aperture=(uintptr_t)bars;
    cfg[0]=0x43a014e4;cfg[1]=0x100006;cfg[2]=0x02800003;
    cfg[4]=REG|4;cfg[6]=RAM|4;cfg[11]=0x0117106b;
    cfg[0x34/4]=0x48;cfg[0x48/4]=0xac01;cfg[0xac/4]=0x10;
    cfg[WINDOW/4]=COMMON+4096;
    uint32_t *cc=(void *)(bars+(REG-RAM));
    cc[0]=0x13934360;cc[0xfc/4]=0x18107000;
    if(IS("board"))cfg[11]++;
    if(IS("cycle"))cfg[0xac/4]=0x4810;
    if(IS("busy"))cfg[0xb4/4]=32<<16;
    if(IS("silicon"))cc[0]=0x4331;
    air_bcm4360_probe();
    assert(!maps && (passed && retired)==IS("ok"));
    if(IS("board") || IS("profile") || IS("cycle"))assert(!calls && !writes);
    else {
        assert(!(cfg[1]&MASTER));
        if(IS("busy"))assert(!retired && !calls && delays==2000);
        else if(IS("partial") || IS("silicon"))assert(!calls && retired);
        else {
            assert(calls==1 && detaches==!IS("failure") && frees==1);
            assert(retired!=IS("restore"));
            if(IS("master"))assert(air_result.refused==BAD_CFG && config_refused==4);
        }
        if(!IS("restore"))assert(cfg[WINDOW/4]==COMMON+4096);
    }
    printf("PASS BCM4360 %s\n",scenario);
}
