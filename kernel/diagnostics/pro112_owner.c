/* Standalone stop-before-store diagnostic. No boot registration. The PCI
 * owner observes an already fenced Pro. It never establishes or releases
 * that fence, maps a BAR or hands a hardware pointer to STA. */
#include <limine.h>
#include <srvros/display_profile.h>
#include <srvros/pci.h>
#include <srvros/timer.h>
#include <srvros/vmm.h>
#include "pro112_admission.h"
#include "pro112_owner.h"
#include "../src/drivers/intel_alias_ram.inc"

extern bool pro112_fence_held(void);
extern uint32_t pro112_wlan_rp03_device(void);

static const struct vmm_physical_span bars[]={{0xa0600000,8},{0xa0400000,512}};
static struct intel_alias_ram_catalog catalog;
static struct pro112_stop_receipt receipt;
static struct sta_result result;
static bool claimed,armed;
static uint64_t root;
static uint32_t config[64];
enum { COMMON_PAGE=0x18000000, CHIP_ID=0x15034360, EROM_PAGE=0x1810a000 };
/* The control run leaves both saved words zero. */
static uint32_t saved_chip,saved_erom;
static const struct pci_device *card,*port;

/* A pointer into either aperture resolves only to private RAM. No actual
 * physical addresses for pool allocations are computed. */
static _Alignas(4096) struct pro112_scratch {
    uint32_t regs[32768/4];
    uint8_t ram[2097152],pool[65536];
} scratch;

static bool blank(size_t length) {
    const volatile uint8_t *p=(const volatile uint8_t *)&scratch;
    for(size_t i=0;i<length;i++)if(p[i])return false;
    return true;
}

static bool unmapped(void) {
    struct vmm_alias_inventory inv;
    struct vmm_unmapped_detail why;
    if(!root || !vmm_diagnostic_sole_kernel_root(root))return false;
    for(unsigned i=0;i<catalog.count;i++) {
        const struct vmm_alias_ram *r=&catalog.ranges[i];
        for(unsigned j=0;j<2;j++)
            if(bars[j].physical<r->base+r->length &&
               r->base<bars[j].physical+4096ull*bars[j].pages)return false;
    }
    return vmm_diagnostic_kernel_physical_unmapped(root,bars,2,39,
             catalog.ranges,catalog.count,&inv,&why);
}

static bool route(void) {
    const struct pci_device *rp=NULL,*ep=NULL;
    uint64_t count=pci_device_count();
    if(count<2 || count>=PCI_MAX_DEVICES)return false;
    for(uint64_t i=0;i<count;i++) {
        const struct pci_device *d=pci_device_at(i);
        if(!d)return false;
        if(!d->bus && d->device==28 && d->function==2) {
            if(rp)return false;
            rp=d;
        }
        if(d->bus==2) {
            if(ep || d->device || d->function)return false;
            ep=d;
        }
    }
    if(!rp || !ep || (card && (ep!=card || rp!=port)) ||
       ep->vendor_id!=0x14e4 || ep->device_id!=0x43a0 || ep->revision!=3 ||
       ep->class_code!=2 || ep->subclass!=0x80 || ep->prog_if || ep->header_type ||
       ep->bar[0]!=0xa0600004 || ep->bar[1] || ep->bar[2]!=0xa0400004 || ep->bar[3])
        return false;
    card=ep;port=rp;
    return true;
}

static bool snapshot(void) {
    /* Require unique segment-zero ECAM coverage of BOTH buses before
     * conventional config reads, which would otherwise allow CF8 fallback. */
    uint32_t header;
    if(!display_profile_is_pro112_board() || !vmm_diagnostic_sole_kernel_root(root) ||
       !route() || !pci_read_extended_config32(port,0x100,&header) || header ||
       !pci_read_extended_config32(card,0x100,&header) || header!=0x13c10001 ||
       !pro112_fence_held() || pci_read_config32(port,0x48)!=receipt.port_status)return false;
    for(unsigned i=0;i<sizeof pro112_endpoint/sizeof *pro112_endpoint;i++) {
        unsigned off=pro112_endpoint[i].offset;
        uint32_t value=pci_read_config32(card,off);
        if(value!=pro112_endpoint[i].expected)return false;
        if(!receipt.entered)config[off/4]=value;
    }
    uint32_t value=pci_read_config32(card,0x88);
    if(!receipt.entered)config[0x88/4]=value;
    return !value && pci_read_config32(card,0xd4)==0x400 &&
           pci_read_config32(card,0xd4)==0x400 && pci_read_config32(card,0x88)==0 &&
           pci_read_config32(card,0)==0x43a014e4 && pro112_fence_held();
}

/* The adapter samples WIN before entering STA. STA reads +88 and WIN.
 * Only after the modeled selection may it walk the saved PCI capabilities.
 * Repeated offsets are intentional. No callback performs a PCI read. */
static const unsigned order[]={0x80,0x88,0x80, 8,12,4,0x34,0x48,0x48,0x58,0x58,0x68,0x68,0xac};
enum { BEFORE_SELECT=3, THROUGH_CAPS=sizeof order/sizeof *order };
_Static_assert(sizeof order==sizeof receipt.offsets,"PCI receipt size");
static unsigned read_snapshot(unsigned off) {
    unsigned i=receipt.cfg_reads++;
    if(i>=THROUGH_CAPS)return UINT32_MAX;
    receipt.offsets[i]=off;
    if(off!=order[i] || (i>=BEFORE_SELECT && !receipt.simulated_window))return UINT32_MAX;
    return config[off/4];
}

static bool selector(unsigned off,unsigned value) {
    receipt.requests++;
    receipt.offset=off;
    receipt.value=value;
    if(!saved_chip || receipt.requests!=1 || off!=0x80 || value!=COMMON_PAGE ||
       receipt.cfg_reads!=BEFORE_SELECT || result.step!=2 || result.refused ||
       !blank(offsetof(struct pro112_scratch,pool)))return false;
    /* Only expose the two previously verified dwords in the private
     * aperture. Neither the saved selector nor the real PCI state changes. */
    scratch.regs[0]=saved_chip;
    scratch.regs[0xfc/4]=saved_erom;
    receipt.simulated_window=value;
    return true;
}

/* Called only for 32-bit reads. Check the entire pointer before allowing
 * the OSL load, even if an unrelated address has the same low dword. */
bool pro112_owner_read(uintptr_t address,unsigned window) {
    if(!saved_chip || window!=COMMON_PAGE || receipt.simulated_window!=window ||
       receipt.requests!=1 || receipt.cfg_reads!=THROUGH_CAPS || result.step!=2 ||
       result.refused || receipt.replies!=result.reads || receipt.replies>=2)return false;
    unsigned index=receipt.replies?0xfc/4:0;
    if(address!=(uintptr_t)&scratch.regs[index] ||
       scratch.regs[index]!=(index?EROM_PAGE:CHIP_ID))return false;
    if(index)receipt.erom=scratch.regs[index];
    else receipt.chip=scratch.regs[index];
    receipt.replies++;
    return true;
}

static bool retire_aperture(void) {
    if(receipt.simulated_window) {
        if(scratch.regs[0]!=CHIP_ID || scratch.regs[0xfc/4]!=EROM_PAGE)return false;
        scratch.regs[0]=scratch.regs[0xfc/4]=0;
    }
    return blank(offsetof(struct pro112_scratch,pool));
}

static const struct sta_bus ops={
    .regs=(volatile uint8_t *)scratch.regs,.ram=scratch.ram,.pool=scratch.pool,
    .base=0xa0600000,.ram_base=0xa0400000,
    .physical=0x1000000,.capacity=sizeof scratch.pool,
    .read=read_snapshot,.write=selector,.now=timer_monotonic_us,.delay=timer_delay_us
};

bool pro112_owner_take(const struct sta_bus *candidate,struct sta_result *out) {
    if(!armed || candidate!=&ops || out!=&result)return false;
    armed=false;
    receipt.entered=true;
    return true;
}

static const struct pro112_stop_receipt *observe(const struct limine_memmap_response *map,
                                                 bool common,uint32_t chip,uint32_t erom) {
    if(claimed)return NULL;
    claimed=true;
    if(common && (chip!=CHIP_ID || erom!=EROM_PAGE))return &receipt;
    saved_chip=chip;
    saved_erom=erom;
    root=vmm_kernel_address_space();
    receipt.port_status=pro112_wlan_rp03_device();
    if((receipt.port_status!=0x10000e && receipt.port_status!=0x11000e) ||
       !timer_reference_ready() || !display_profile_is_pro112_board() ||
       !intel_alias_ram_prepare(&catalog,map) || !unmapped() || !blank(sizeof scratch) || !snapshot())
        return &receipt;

    armed=true;
    receipt.interrupted=pro112_stop_attach(&ops,&result);
    armed=false;
    receipt.refused=result.refused;
    receipt.detail=result.detail;
    receipt.allocated=result.allocated;
    receipt.peak=result.peak;
    receipt.timers=result.timers;
    receipt.callbacks=result.callbacks;
    receipt.timed_out=result.timed_out;
    receipt.unexpected=!retire_aperture() ||
        result.reads!=receipt.replies || result.writes || result.attached || result.queried ||
        result.ring_count || result.map_count || result.active || result.packets ||
        result.attempted || result.mastered || result.published || result.activation ||
        result.up || result.powered || result.pending || result.init_calls || result.reset_calls;
    volatile uint8_t *p=(volatile uint8_t *)&scratch;
    for(size_t i=0;i<sizeof scratch;i++)p[i]=0;
    receipt.scrubbed=blank(sizeof scratch);
    receipt.exit_unmapped=unmapped();
    receipt.exit_stable=snapshot();
    /* A refusal is the observation. No PCI restore write is permitted,
     * including on drift. An interrupted core is never called again. */
    bool sequence=common ?
        receipt.simulated_window==COMMON_PAGE && receipt.cfg_reads==THROUGH_CAPS &&
        receipt.replies==2 && receipt.chip==CHIP_ID && receipt.erom==EROM_PAGE &&
        receipt.requests==2 && receipt.value==EROM_PAGE :
        !receipt.simulated_window && receipt.cfg_reads==BEFORE_SELECT &&
        !receipt.replies && receipt.requests==1 && receipt.value==COMMON_PAGE;
    receipt.expected_stop=receipt.entered && receipt.interrupted && !receipt.timed_out &&
        !receipt.unexpected && result.step==2 && result.detail==0x80 && !result.error &&
        !receipt.timers && receipt.callbacks==(common?17u:3u) &&
        sequence && receipt.offset==0x80 &&
        receipt.scrubbed && receipt.exit_unmapped && receipt.exit_stable;
    return &receipt;
}

const struct pro112_stop_receipt *pro112_owner_once(const struct limine_memmap_response *map) {
    return observe(map,false,0,0);
}

const struct pro112_stop_receipt *pro112_chipcommon_once(const struct limine_memmap_response *map,
                                                        uint32_t chip,uint32_t erom) {
    return observe(map,true,chip,erom);
}
