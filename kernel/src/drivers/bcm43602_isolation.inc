/* Inventory only. A global translation bit never grants DMA permission.
 * No root pointer is followed, no remapper or device MMIO is written. */
#include <srvros/acpi.h>
#include <srvros/intel_dma_observe.h>
#include <limine.h>
extern volatile struct limine_memmap_request memmap_request;

static bool wifi_route(const struct pci_device *d,unsigned *masters) {
    uint64_t n=pci_device_count();
    if(!n || n>=PCI_MAX_DEVICES || !matches(d)) return false;
    unsigned bridges=0,children=0;
    *masters=0;
    for(uint64_t i=0;i<n;i++) {
        const struct pci_device *p=pci_device_at(i);
        if(!p) return false;
        if(p->bus==3) {
            if(p!=d) return false;
            children++;
        }
        if(!p->bus && p->device==28 && p->function==2) {
            if(pci_read_config32(p,0)!=0x9c948086 || pci_read_config32(p,8)!=0x060400e3 ||
               (pci_read_config32(p,0x18)&0xffffff)!=0x030300) return false;
            bridges++;
        }
        if(p!=d && !(p->bus==0 && p->device==2 && !p->function)) {
            uint16_t cmd=pci_read_config16(p,COMMAND);
            if(cmd==UINT16_MAX) return false;
            if(cmd&MASTER) (*masters)++;
        }
    }
    return bridges==1 && children==1;
}

/* Match the pinned Apple Broadwell DMAR including the GPU-only RMRR.
 * Accept a reserved page or an explicit DRHD in the known firmware gap. */
static bool wifi_unit(void) {
    const struct acpi_table_info *table=NULL;
    uint64_t count=acpi_table_count();
    if(!count || count>128) return false;
    for(uint64_t i=0;i<count;i++) {
        const struct acpi_table_info *t=acpi_table_at(i);
        if(!t) return false;
        const char *s=t->signature;
        if(s[0]=='D' && s[1]=='M' && s[2]=='A' && s[3]=='R') {
            if(table || t->length!=INTEL_DMA_TABLE_BYTES || !t->physical_address ||
               t->physical_address>UINT64_MAX-t->length) return false;
            table=t;
        }
    }
    struct intel_dma_topology top;
    if(!table || !intel_dma_table(pmm_phys_to_virt(table->physical_address),table->length,&top) ||
       top.hash!=INTEL_DMA_DMAR_HASH || top.other_unit!=INTEL_DMA_AIR_PEER_UNIT) return false;
    const struct limine_memmap_response *map=memmap_request.response;
    if(!map || !map->entries || !map->entry_count || map->entry_count>4096) return false;
    const struct limine_memmap_entry *lo=NULL,*hi=NULL;
    bool reserved=false;
    for(uint64_t i=0;i<map->entry_count;i++) {
        const struct limine_memmap_entry *e=map->entries[i];
        if(!e || !e->length || e->base>UINT64_MAX-e->length) return false;
        uint64_t end=e->base+e->length;
        if(end<=top.other_unit) {
            if(!lo || end>lo->base+lo->length) lo=e;
        } else if(e->base>=top.other_unit+4096) {
            if(!hi || e->base<hi->base) hi=e;
        } else {
            if(reserved || e->type!=LIMINE_MEMMAP_RESERVED || e->base>top.other_unit ||
               end<top.other_unit+4096) return false;
            reserved=true;
        }
    }
    if(reserved) return true;
    if(lo && hi) console_printf("bcm43602-dma: gap_begin=%x gap_end=%x\n",lo->base+lo->length,hi->base);
    return lo && hi && lo->type==LIMINE_MEMMAP_RESERVED && hi->type==LIMINE_MEMMAP_RESERVED &&
           lo->base==0xfed1c000 && lo->length==0x4000 && hi->base==0xffd70000 && hi->length==0x30000;
}

#ifdef BCM43602_HOST_TEST
static bool wifi_register(void *,uint32_t,uint32_t *);
#else
static bool wifi_register(void *ctx,uint32_t off,uint32_t *out) {
    if((off&3) || !(off==0 || off==8 || off==12 || off==16 || off==20 ||
                    off==28 || off==32 || off==36)) return false;
    *out=((const volatile uint32_t *)ctx)[off/4];
    return true;
}
#endif

#ifdef PRO121_VTD_PAIR
#include "../../diagnostics/pro121_efi_pair.h"
static uint32_t pair_word(void *ctx,unsigned off) {
    uint32_t value;
    if(off==184 || off==188)return ((const volatile uint32_t *)ctx)[off/4];
    return wifi_register(ctx,off,&value)?value:UINT32_MAX;
}
#endif
static bool wifi_untranslated;
static bool wifi_observe(const struct pci_device *d,uint64_t root) {
    wifi_untranslated=false;
    unsigned masters=0,after=0;
    uint64_t pa=0;
    if(!wifi_route(d,&masters) || !wifi_unit() || !vmm_diagnostic_sole_kernel_root(root) ||
       vmm_virt_to_phys_in_space(root,aperture,&pa) || pci_read_config16(d,COMMAND)!=MEMORY ||
       !drained(d)) return false;
    console_printf("bcm43602-dma: rid=0300 bridge=00:1c.2 unit=fed91000 other_masters=%u\n",
                   (uint64_t)masters);
    if(!vmm_map_page_in_space(root,aperture,INTEL_DMA_AIR_PEER_UNIT,
#ifdef PRO121_VTD_PAIR
                              VMM_PAGE_WRITE_THROUGH|
#endif
                              VMM_PAGE_CACHE_DISABLE|VMM_PAGE_NO_EXECUTE)) return false;
    struct intel_dma_sample s[2]={0};
    const struct intel_dma_io io={.ctx=(void *)(uintptr_t)aperture,.read=wifi_register};
    bool ok=vmm_virt_to_phys_in_space(root,aperture,&pa) && pa==INTEL_DMA_AIR_PEER_UNIT;
#ifdef PRO121_VTD_PAIR
    ok=ok && vmm_kernel_mmio_pat3_matches(root,aperture,INTEL_DMA_AIR_PEER_UNIT,39,false);
#endif
    for(unsigned i=0;ok && i<2;i++) {
        if(i && !timer_delay_us(20000)) {ok=false;break;}
        ok=pci_read_config16(d,COMMAND)==MEMORY && intel_dma_read_endpoint(&s[i],&io) &&
           s[i].version==0x10 && s[i].cap==0xd2008c20660462ull && s[i].ecap==0xf010da &&
           s[i].before==s[i].after && s[i].reads==12;
        if(ok) console_printf("bcm43602-dma: sample=%u gsts=%x translation=%u root_present=%u\n",
            (uint64_t)i,(uint64_t)s[i].after,(uint64_t)(s[i].after>>31),(uint64_t)(s[i].root!=0));
    }
#ifdef PRO121_VTD_PAIR
    ok=ok && s[0].root==s[1].root && s[0].after==s[1].after &&
       pci_read_config16(d,COMMAND)==MEMORY && drained(d) && wifi_unit() &&
       vmm_kernel_mmio_pat3_matches(root,aperture,INTEL_DMA_AIR_PEER_UNIT,39,false) &&
       pro121_pair_sample(pair_word,io.ctx,s[1].root,s[1].after) &&
       vmm_kernel_mmio_pat3_matches(root,aperture,INTEL_DMA_AIR_PEER_UNIT,39,false) &&
       pro121_pair_ready();
#endif
    bool removed=vmm_unmap_page_in_space(root,aperture,&pa) && pa==INTEL_DMA_AIR_PEER_UNIT &&
                 !vmm_virt_to_phys_in_space(root,aperture,&pa);
    console_printf("bcm43602-dma: unmapped=%u\n",(uint64_t)removed);
    bool observed=removed && ok && s[0].root==s[1].root && s[0].after==s[1].after &&
           wifi_route(d,&after) && masters==after && wifi_unit() && vmm_diagnostic_sole_kernel_root(root);
    wifi_untranslated=observed && !(s[0].after>>31);
    return observed;
}

/* Two snapshots of the enumerated functions, never a DMA activity meter.
 * Only configuration reads. No BAR sizing, capability walks or device PM. */
struct wifi_peer {
    uint16_t rid,command;
    uint32_t id,class_rev,buses;
    uint8_t header;
};
static struct wifi_peer wifi_before[PCI_MAX_DEVICES];
static unsigned wifi_count;

static bool wifi_peer_read(const struct pci_device *p,struct wifi_peer *out) {
    if(!p || p->device>31 || p->function>7) return false;
    uint32_t id=pci_read_config32(p,0),cr=pci_read_config32(p,8);
    uint8_t h=pci_read_config8(p,14);
    uint16_t cmd=pci_read_config16(p,COMMAND);
    if(id!=((uint32_t)p->device_id<<16 | p->vendor_id) || (id&65535)==65535 ||
       cr!=((uint32_t)p->class_code<<24 | (uint32_t)p->subclass<<16 |
            (uint32_t)p->prog_if<<8 | p->revision) || cr==UINT32_MAX ||
       h!=p->header_type || (h&127)>1 || cmd==UINT16_MAX) return false;
    uint32_t buses=0;
    if((h&127)==1) {
        buses=pci_read_config32(p,0x18)&0xffffff;
        if((cr>>16)!=0x0604 || (buses&255)!=p->bus || !((buses>>8)&255) ||
           ((buses>>8)&255)>(buses>>16)) return false;
    } else if((cr>>16)==0x0604) return false;
    *out=(struct wifi_peer){(uint16_t)(p->bus<<8 | p->device<<3 | p->function),cmd,id,cr,buses,h};
    return true;
}

static bool wifi_requesters_begin(void) {
    uint64_t n=pci_device_count();
    wifi_count=0;
    if(!n || n>=PCI_MAX_DEVICES) return false;
    for(unsigned i=0;i<n;i++) {
        if(!wifi_peer_read(pci_device_at(i),wifi_before+i)) return false;
        for(unsigned j=0;j<i;j++) if(wifi_before[j].rid==wifi_before[i].rid) return false;
    }
    wifi_count=(unsigned)n;
    return true;
}

#include "bcm43602_engines.inc"

void bcm43602_requesters_after_drivers(void) {
    unsigned n=wifi_count;
    wifi_count=0;
    if(!n) return;
    const struct pci_device *d=endpoint();
    bool valid=d && n==pci_device_count() && matches(d) && pci_read_config16(d,COMMAND)==MEMORY;
    unsigned early=0,late=0;
    for(unsigned i=0;valid && i<n;i++) {
        const struct wifi_peer *p=&wifi_before[i];
        struct wifi_peer q;
        if(!wifi_peer_read(pci_device_at(i),&q) || q.rid!=p->rid || q.id!=p->id ||
           q.class_rev!=p->class_rev || q.buses!=p->buses || q.header!=p->header) {
            valid=false;break;
        }
        if(p->rid!=0x300 && p->rid!=0x10) {
            early+=!!(p->command&MASTER);
            late+=!!(q.command&MASTER);
        }
        console_printf("bcm43602-peer: rid=%u id=%u class_rev=%u header=%u buses=%u early=%u late=%u\n",
            (uint64_t)p->rid,(uint64_t)p->id,(uint64_t)p->class_rev,(uint64_t)p->header,
            (uint64_t)p->buses,(uint64_t)p->command,(uint64_t)q.command);
    }
    bool fenced=d && pci_read_config16(d,COMMAND)==MEMORY && drained(d);
    if(audit_armed && valid && fenced) audit_owned();
    console_printf("bcm43602-peers: count=%u early=%u late=%u stable=%u fenced=%u live_allowed=0\n",
        (uint64_t)n,(uint64_t)early,(uint64_t)late,(uint64_t)valid,(uint64_t)fenced);
}

static void wifi_isolation(bool requesters,bool engines) {
    audit_armed=audit_completed=false;
    firmware_marker(false,"WIFI DMA 01  Checking PCI requester and fencing card\n");
    const struct pci_device *d=endpoint();
    if(!d || !laptop_pro121_identity() || !matches(d)) {
        console_write("bcm43602: refused identity\n");return;
    }
    uint16_t cmd=pci_read_config16(d,COMMAND);
    if((cmd&~MASTER)!=MEMORY || !timer_reference_ready()) {
        console_write("bcm43602: refused PCI state or clock\n");return;
    }
    if(cmd&MASTER) pci_write_config16(d,COMMAND,MEMORY);
    firmware_marker(false,"WIFI DMA 02  Observing shared VT-d unit\n");
    bool observed=wifi_observe(d,vmm_kernel_address_space());
    bool fenced=pci_read_config16(d,COMMAND)==MEMORY && drained(d);
    console_printf("bcm43602-dma: observed=%u fenced=%u domain_verified=0 live_allowed=0\n",
                   (uint64_t)observed,(uint64_t)fenced);
    if(requesters && observed && fenced) {
        if(!wifi_requesters_begin()) console_write("bcm43602: refused requester snapshot\n");
        else if(engines) {
            audit_armed=audit_inherited(d);
            console_printf("bcm43602-engines: complete=%u camera_mmio=0 peer_writes=0\n",(uint64_t)audit_armed);
        }
    }
    if(engines) firmware_marker(true,audit_armed?"WIFI DMA 05  Engine audit recorded, Wi-Fi fenced\n":
                                                "WIFI DMA 05  Audit incomplete, no request\n");
    else firmware_marker(true,observed && fenced?"WIFI DMA 03  Observation complete, DMA blocked\n":
                                          "WIFI DMA 03  Observation incomplete, no request\n");
}

static bool live_fence(void) {
    const struct pci_device *d=endpoint();
    return wifi_untranslated && ssd_pin(false) && d && matches(d) &&
           pci_read_config16(d,COMMAND)==MEMORY && drained(d);
}

bool bcm43602_engine_fenced(void) {
    return audit_armed && live_fence();
}

/* audit_owned consumes the early gate. Never reopen it for an exit check. */
bool bcm43602_exit_fenced(void) {
    return audit_completed && !audit_armed && live_fence();
}
