/* A one-shot, no-bus-master client. Runs on the boot CPU after the display
 * handoff, before the first user address space or peripheral IRQ handlers. */
#include "bcm4360_sta.h"
#include <srvros/console.h>
#include <srvros/display_profile.h>
#include <srvros/pci.h>
#include <srvros/pmm.h>
#include <srvros/timer.h>
#include <srvros/vmm.h>

enum { MEM=2, MASTER=4, INTX_OFF=1024, RAM=0xc1000000u, REG=0xc1200000u,
       PAGES=520, ARENA=1024, WINDOW=0x80, COMMON=0x18000000 };
#ifdef SRVROS_BCM4360_MODEL
static uint64_t aperture;
#else
static const uint64_t aperture=0xffffc001f0000000ull;
#endif
static const struct pci_device *card;
static struct sta_result air_result;
static const char *phase="not-run";
static unsigned chip, erom, command, cap_pm, cap_pcie, power, config_refused, refused_value;
static bool matched, retired=true, passed;
static uint64_t elapsed;

/* Only the BAR window registers can change. Never forward a write to PCI
 * command, interrupt routing, resources, link controls or power management. */
static const unsigned windows[]={ WINDOW,0x70,0x74,0x78,0x84 };
static uint32_t original[sizeof windows/sizeof *windows];
static bool changed[sizeof windows/sizeof *windows];

static unsigned cfg_read(unsigned offset) { return pci_read_config32(card,offset); }
static bool cfg_write(unsigned offset,unsigned value) {
    if(cfg_read(offset)==value)return true;
    for(unsigned i=0;i<sizeof windows/sizeof *windows;i++) {
        if(offset!=windows[i] || original[i]==UINT32_MAX)continue;
        if((value<COMMON || value>=0x18200000 || (value&4095)) && value!=original[i])break;
        changed[i]=true;
        pci_write_config32(card,offset,value);
        return cfg_read(offset)==value;
    }
    if(!config_refused) { config_refused=offset;refused_value=value; }
    return false;
}

static bool identity(const struct pci_device *p) {
    return p && p->bus==3 && !p->device && !p->function && !p->header_type && !p->prog_if &&
        p->bar[0]==(REG|4) && !p->bar[1] && p->bar[2]==(RAM|4) && !p->bar[3] &&
        !pci_read_config8(p,0x0e) &&
        p->vendor_id==0x14e4 && p->device_id==0x43a0 && p->revision==3 &&
        p->class_code==2 && p->subclass==0x80 &&
        pci_read_config32(p,0)==0x43a014e4 && pci_read_config32(p,8)==0x02800003 &&
        pci_read_config32(p,0x2c)==0x0117106b &&
        pci_read_config32(p,0x10)==(REG|4) && !pci_read_config32(p,0x14) &&
        pci_read_config32(p,0x18)==(RAM|4) && !pci_read_config32(p,0x1c);
}
static bool capabilities(void) {
    if(!(pci_read_config16(card,6)&16))return false;
    unsigned pos=pci_read_config8(card,0x34);
    uint64_t seen=0;
    while(pos) {
        if(pos<0x40 || (pos&3) || (seen&(1ull<<(pos/4))))return false;
        seen|=1ull<<(pos/4);
        unsigned id=pci_read_config8(card,pos);
        if(id==1) {
            if(cap_pm || pos>0xf8)return false;
            cap_pm=pos;
        }
        if(id==0x10) {
            if(cap_pcie || pos>0xf4)return false;
            cap_pcie=pos;
        }
        pos=pci_read_config8(card,pos+1);
    }
    if(!cap_pm || !cap_pcie)return false;
    /* WIN2 has a different location on PCIe Gen2 chips. Reject any
     * layout in which an allowed selector overlaps a standard capability. */
    for(unsigned i=0;i<sizeof windows/sizeof *windows;i++)
        if((windows[i]>=cap_pm && windows[i]<cap_pm+8) ||
           (windows[i]>=cap_pcie && windows[i]<cap_pcie+60))return false;
    return true;
}
static bool drained(void) {
    for(unsigned i=0;i<1000;i++) {
        unsigned status=pci_read_config16(card,cap_pcie+10);
        if(status==0xffff)return false;
        if(!(status&32))return true;
        if(!timer_delay_us(10))return false;
    }
    return false;
}

static bool fence(unsigned target) {
    pci_write_config16(card,4,target);
    return pci_read_config16(card,4)==target && drained();
}

static void attach(void) {
    uint64_t pool=pmm_alloc_frames_tagged(ARENA,PMM_FRAME_DMA);
    phase="pool";
    if(!pool)return;
    if(pool<=(1ull<<32)-ARENA*4096) {
        const struct sta_bus ops={
            .regs=(volatile void *)(aperture+REG-RAM),.ram=(volatile void *)aperture,
            .base=REG,.ram_base=RAM,.pool=pmm_phys_to_virt(pool),.physical=pool,.capacity=ARENA*4096,
            .read=cfg_read,.write=cfg_write,.now=timer_monotonic_us,.delay=timer_delay_us
        };
        console_write("BCM4360  Checking the driver and board revision with DMA disabled.\n");
        console_sync();
        uint64_t start=timer_monotonic_us();
        passed=sta_attach(&ops,&air_result);
        elapsed=timer_monotonic_us()-start;
        phase=passed?"detached":"attach";
    }
    if(!(pci_read_config16(card,4)&MASTER) && drained())pmm_free_frame_range(pool,ARENA);
    else retired=false; /* quarantine until reset */
}

void air_bcm4360_probe(void) {
    phase="profile";
    matched=sta_matches(0x14e4,0x43a0);
    if(!matched || !display_profile_is_air72_board())return;
    phase="pci";
    for(uint64_t i=0;i<pci_device_count();i++) {
        const struct pci_device *p=pci_device_at(i);
        if(identity(p)) {
            if(card)return;
            card=p;
        }
    }
    if(!card || !capabilities())return;
    uint64_t root=vmm_kernel_address_space();
    command=pci_read_config16(card,4);
    power=pci_read_config16(card,cap_pm+4);
    phase="admission";
    if(command==0xffff || (power&3) || !timer_reference_ready() ||
       !vmm_diagnostic_sole_kernel_root(root))return;
    unsigned leave=command&~MASTER;
    phase="fence";
    retired=fence(leave|INTX_OFF|MEM);
    if(!retired) { (void)fence(leave|INTX_OFF);return; }
    phase="mapping";
    unsigned count=0;
    const uint64_t flags=VMM_PAGE_CACHE_DISABLE|VMM_PAGE_WRITE_THROUGH|VMM_PAGE_NO_EXECUTE|VMM_PAGE_WRITABLE;
    for(;count<PAGES;count++) {
        uint64_t va=aperture+count*4096,pa;
        if(vmm_virt_to_phys_in_space(root,va,&pa) ||
           !vmm_map_page_in_space(root,va,RAM+count*4096,flags))break;
    }
    if(count==PAGES) {
        for(unsigned i=0;i<sizeof windows/sizeof *windows;i++)original[i]=cfg_read(windows[i]);
        phase="selector";
        if(original[0]!=UINT32_MAX && cfg_write(WINDOW,COMMON)) {
            volatile uint32_t *cc=(void *)(aperture+REG-RAM);
            chip=cc[0];erom=cc[0xfc/4];
            phase="silicon";
            if((chip&0xffff)==0x4360 && erom>=0x18100000 && erom<0x18200000 && !(erom&4095) &&
               cfg_write(WINDOW,original[0]) && identity(card) &&
               pci_read_config16(card,4)==(leave|INTX_OFF|MEM) && drained())attach();
        }
        for(unsigned i=0;i<sizeof windows/sizeof *windows;i++)
            if(changed[i] && !cfg_write(windows[i],original[i]))retired=false;
    }
    while(count) {
        uint64_t pa=0;
        count--;
        if(!vmm_unmap_page_in_space(root,aperture+count*4096,&pa) || pa!=RAM+count*4096)retired=false;
    }
    /* Retain INTx masking after touching the core. No SrvrOS interrupt
     * handler is registered for this card. Do not restore inherited BME. */
    if(!fence(leave|INTX_OFF) || !identity(card))retired=false;
}

bool air_bcm4360_retired(void) { return retired; }

#define U(x) ((uint64_t)(x))
void air_bcm4360_result(void) {
    console_printf("air-bcm4360: cmd=%x pm_cap=%x pcie_cap=%x power=%x chip=%x erom=%x denied=%x value=%x\n",
        U(command),U(cap_pm),U(cap_pcie),U(power),U(chip),U(erom),U(config_refused),U(refused_value));
    console_printf("air-bcm4360: attach=%u error=%u queried=%u pending=%u refused=%u detail=%x allocated=%u peak=%u timers=%u reads=%u writes=%u us=%u\n",
        U(air_result.attached),U(air_result.error),U(air_result.queried),U(air_result.pending),U(air_result.refused),U(air_result.detail),
        U(air_result.allocated),U(air_result.peak),U(air_result.timers),U(air_result.reads),U(air_result.writes),elapsed);
    const struct sta_revision *r=&air_result.rev;
    console_printf("air-bcm4360: chip=%x rev=%u d11=%u phy=%u phyrev=%u radio=%x board=%x boardrev=%x nvram=%u\n",
        U(r->chip),U(r->chiprev),U(r->core),U(r->phy),U(r->phyrev),U(r->radio),U(r->board),U(r->boardrev),U(r->nvram));
    console_printf("air-bcm4360-result: match=%u phase=%s retired=%u ready=%u\n",
        U(matched),phase,U(retired),U(passed && retired));
}
