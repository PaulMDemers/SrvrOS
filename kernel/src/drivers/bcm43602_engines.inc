/* Opt-in on the RAM-only desktop. These are instantaneous observations,
 * never permission to reset an engine, use its buffers or switch roots. */
#include "pro121_dma_audit.h"
#include "../memory/pmm_boot_dma.h"
static bool audit_armed, audit_completed;
static uint64_t audit_frames[768];
static unsigned audit_count;

static bool audit_range(uint64_t pa,uint64_t count) {
    if(!pa || (pa&4095) || !count || count>768-audit_count ||
       pa>(1ull<<39)-count*4096 || !pmm_frames_have_tag(pa,count,PMM_FRAME_DMA)) return false;
    for(unsigned i=0;i<count;i++,pa+=4096) {
        for(unsigned j=0;j<audit_count;j++) if(audit_frames[j]==pa) return false;
        audit_frames[audit_count++]=pa;
    }
    return true;
}
static bool audit_read(unsigned off,unsigned width,uint32_t *value);

/* AHCI 1.3.1 sections 3.3.1-4 and 9.3.3. The only implemented port on
 * this controller is port zero. Never translate or follow a device pointer.
 * The PMM lookup reads allocator metadata only. */
struct ssd_snapshot { uint64_t clb,fb; unsigned fis_bytes; bool wide; };
struct ssd_region { uint64_t begin,end; unsigned type; };
static struct ssd_snapshot ssd_first;
static bool ssd_seen,ssd_stable;
enum { SSD_GAP=9, SSD_MIXED=10, SSD_UNKNOWN=11, SSD_NO_TAG=8 };

static struct ssd_region ssd_region_for(uint64_t page) {
    const struct limine_memmap_response *map=memmap_request.response;
    const struct ssd_region unknown={0,0,SSD_UNKNOWN};
    struct ssd_region result={0,0,SSD_GAP};
    if(!map || !map->entries || !map->entry_count || map->entry_count>4096 ||
       page%4096 || page>=(1ull<<39)) return unknown;
    for(uint64_t i=0;i<map->entry_count;i++) {
        const struct limine_memmap_entry *e=map->entries[i];
        if(!e || !e->length || e->base>UINT64_MAX-e->length) return unknown;
        uint64_t end=e->base+e->length;
        if(e->base>=page+4096 || end<=page) continue;
        if(result.type!=SSD_GAP || e->base>page || end<page+4096)
            return (struct ssd_region){0,0,SSD_MIXED};
        if(e->type>8) return unknown;
        result=(struct ssd_region){e->base,end,(unsigned)e->type};
    }
    return result;
}

static unsigned ssd_frame_tag(uint64_t page) {
    for(unsigned t=PMM_FRAME_FREE;t<=PMM_FRAME_DMA;t++)
        if(pmm_frames_have_tag(page,1,(enum pmm_frame_tag)t)) return t;
    return SSD_NO_TAG;
}

static bool ssd_base(unsigned off,bool wide,unsigned size,uint64_t *base) {
    uint32_t lo,hi=0,again=0;
    if((wide && !audit_read(off+4,4,&hi)) || !audit_read(off,4,&lo) ||
       (wide && (!audit_read(off+4,4,&again) || again!=hi))) return false;
    *base=((uint64_t)hi<<32)|lo;
    return *base && *base<=(1ull<<39)-size && !(*base&(size-1));
}

static bool ssd_capture(unsigned pass,uint32_t cap,uint32_t ctl,uint32_t pi,uint32_t cmd) {
    if(!pass) ssd_seen=ssd_stable=false;
    if(!wifi_untranslated || pi!=1 || !(ctl&(1u<<31)) || (ctl&1)) return false;
    uint32_t fbs=0;
    if((cap&(1u<<16)) && (cmd&(1u<<22)) && !audit_read(0x140,4,&fbs)) return false;
    struct ssd_snapshot s={.wide=!!(cap&(1u<<31)),.fis_bytes=(fbs&1)?4096:256};
    if(!ssd_base(0x100,s.wide,1024,&s.clb) || !ssd_base(0x108,s.wide,s.fis_bytes,&s.fb))
        return false;
    if(!pass) {ssd_first=s;ssd_seen=true;return true;}
    ssd_stable=pass==1 && ssd_seen && ssd_first.clb==s.clb && ssd_first.fb==s.fb &&
               ssd_first.wide==s.wide && ssd_first.fis_bytes==s.fis_bytes;
    return ssd_stable;
}

/* Each naturally aligned extent fits within one page. Require the
 * observed two-page layout and a unique map entry covering each page. */
static bool ssd_pin(bool install) {
    uint64_t a=ssd_first.clb&~4095ull,b=ssd_first.fb&~4095ull;
    if(!ssd_stable || !a || !b || a==b ||
       ssd_region_for(a).type!=LIMINE_MEMMAP_BOOTLOADER_RECLAIMABLE ||
       ssd_region_for(b).type!=LIMINE_MEMMAP_BOOTLOADER_RECLAIMABLE) return false;
    return install?pmm_pin_boot_dma(a,b):pmm_boot_dma_held(a,b);
}

static void ssd_report(void) {
    if(!ssd_stable) return;
    for(unsigned i=0;i<2;i++) {
        uint64_t base=i?ssd_first.fb:ssd_first.clb,page=base&~4095ull;
        struct ssd_region region=ssd_region_for(page);
        console_printf("bcm43602-ssd: buffer=%u base=%x bytes=%u type=%u begin=%x end=%x tag=%u\n",
            (uint64_t)i,base,(uint64_t)(i?ssd_first.fis_bytes:1024),(uint64_t)region.type,
            region.begin,region.end,(uint64_t)ssd_frame_tag(page));
    }
}

static void ssd_late(unsigned usb_pages) {
    if(!ssd_stable) return;
    for(unsigned i=0;i<2;i++) {
        uint64_t page=(i?ssd_first.fb:ssd_first.clb)&~4095ull;
        unsigned owner=0;
        for(unsigned j=0;j<audit_count;j++) if(page==audit_frames[j]) owner=j<usb_pages?1:2;
        console_printf("bcm43602-ssd: buffer=%u late_tag=%u match=%u\n",
            (uint64_t)i,(uint64_t)ssd_frame_tag(page),(uint64_t)owner);
    }
}

static void audit_owned(void) {
    bool armed=audit_armed;
    audit_armed=false;
    audit_count=0;
    uint64_t before=pmm_tagged_frames(PMM_FRAME_DMA);
    bool usb=pro121_xhci_pages(audit_range);
    unsigned pages=audit_count;
    bool audio=pro121_hda_pages(audit_range);
    uint64_t after=pmm_tagged_frames(PMM_FRAME_DMA);
    console_printf("bcm43602-owners: usb_ok=%u usb_pages=%u hda_ok=%u hda_pages=%u dma_before=%u dma_after=%u\n",
        (uint64_t)usb,(uint64_t)pages,(uint64_t)audio,(uint64_t)(audit_count-pages),before,after);
    ssd_late(pages);
    bool held=ssd_pin(false);
    console_printf("bcm43602-pin: held=%u\n",(uint64_t)held);
    audit_completed=armed && held && usb && audio && before==after && after==audit_count;
    while(audit_count) audit_frames[--audit_count]=0;
}

struct audit_device {uint32_t rid,id,cr,subsystem,bar,slot;};
static const struct audit_device targets[]={
    {0xa0,0x9cb18086,0x0c033003,0x72708086,0xc1800004,0},
    {0xd8,0x9ca08086,0x04030003,0x72708086,0xc1814004,0},
    {0x400,0xa801144d,0x01060101,0xa801144d,0xc1500000,5},
    {0x200,0x157014e4,0x04800000,0x157014e4,0xc1700004,0}
};

/* Conventional capabilities only. Never wake a suspended device. */
static bool audit_power(const struct pci_device *p,unsigned *power,unsigned *pending) {
    *power=4; *pending=2; /* unavailable */
    if(!(pci_read_config16(p,6)&16)) return false;
    unsigned at=pci_read_config8(p,0x34);
    uint64_t seen=0;
    while(at) {
        if(at<64 || at>252 || (at&3) || (seen & (1ull<<(at/4)))) return false;
        seen|=1ull<<(at/4);
        unsigned h=pci_read_config16(p,at);
        if((h&255)==1) {
            if(at>248 || *power!=4) return false;
            uint16_t pm=pci_read_config16(p,at+4);
            if(pm==UINT16_MAX) return false;
            *power=pm&3;
        }
        if((h&255)==16) {
            if(at>240 || *pending!=2) return false;
            uint16_t status=pci_read_config16(p,at+10);
            if(status==UINT16_MAX) return false;
            *pending=(status>>5)&1;
        }
        at=h>>8;
    }
    return *power!=4;
}

static bool audit_read(unsigned off,unsigned width,uint32_t *value) {
    if((width!=1 && width!=2 && width!=4) || off>4096-width || off%width) return false;
    uintptr_t a=aperture+off;
    if(width==1) *value=*(volatile const uint8_t *)a;
    else if(width==2) *value=*(volatile const uint16_t *)a;
    else *value=*(volatile const uint32_t *)a;
    return *value!=(UINT32_MAX>>(32-8*width));
}

static bool audit_sample(unsigned rid,unsigned pass) {
    uint32_t cap,ctl,status;
    if(rid==0xa0) {
        if(!audit_read(0,4,&cap) || cap>>16!=0x100) return false;
        unsigned op=cap&255;
        uint32_t crcr;
        if(op<32 || op>128 || op%4 || !audit_read(op,4,&ctl) ||
           !audit_read(op+4,4,&status) || !audit_read(op+24,4,&crcr)) return false;
        console_printf("bcm43602-xhci: sample=%u run=%u halted=%u resetting=%u not_ready=%u command_running=%u\n",
            (uint64_t)pass,(uint64_t)(ctl&1),(uint64_t)(status&1),(uint64_t)((ctl>>1)&1),
            (uint64_t)((status>>11)&1),(uint64_t)((crcr>>3)&1));
        return true;
    }
    if(rid==0xd8) {
        uint32_t co,ri,pos,mask=0;
        if(!audit_read(0,2,&cap) || !audit_read(8,4,&ctl) || !audit_read(0x4c,1,&co) ||
           !audit_read(0x5c,1,&ri) || !audit_read(0x70,4,&pos)) return false;
        unsigned streams=(cap>>12)+((cap>>8)&15)+((cap>>3)&31);
        if(!streams || streams>30) return false;
        for(unsigned i=0;i<streams;i++) {
            if(!audit_read(0x80+i*32,2,&status)) return false;
            if(status&2) mask|=1u<<i;
        }
        console_printf("bcm43602-hda: sample=%u link=%u corb=%u rirb=%u position=%u streams=%u running=%u\n",
            (uint64_t)pass,(uint64_t)(ctl&1),(uint64_t)((co>>1)&1),(uint64_t)((ri>>1)&1),
            (uint64_t)(pos&1),(uint64_t)streams,(uint64_t)mask);
        return true;
    }
    if(rid!=0x400) return false;
    uint32_t pi,start=0,fis=0,list=0,receive=0,work=0;
    if(!audit_read(0,4,&cap) || !audit_read(4,4,&ctl) || !audit_read(12,4,&pi) ||
       !pi || (pi&~255u) || (cap&31)>7) return false;
    for(unsigned i=0;i<8;i++) {
        uint32_t bit=1u<<i,port=0x100+128*i,ci,act;
        if(!(pi&bit)) continue;
        if(!audit_read(port+0x18,4,&status) || !audit_read(port+0x38,4,&ci) ||
           !audit_read(port+0x34,4,&act)) return false;
        if(!i) (void)ssd_capture(pass,cap,ctl,pi,status);
        if(status&1) start|=bit;
        if(status&16) fis|=bit;
        if(status&0x8000) list|=bit;
        if(status&0x4000) receive|=bit;
        if(ci || act) work|=bit;
    }
    console_printf("bcm43602-ahci: sample=%u enabled=%u ports=%u start=%u fis=%u list_running=%u receive_running=%u issued_or_active=%u\n",
        (uint64_t)pass,(uint64_t)(ctl>>31),(uint64_t)pi,(uint64_t)start,(uint64_t)fis,
        (uint64_t)list,(uint64_t)receive,(uint64_t)work);
    return true;
}

static bool audit_resource(uint64_t page) {
    const struct limine_memmap_response *map=memmap_request.response;
    if(!map || !map->entries || !map->entry_count || map->entry_count>4096) return false;
    for(uint64_t i=0;i<map->entry_count;i++) {
        const struct limine_memmap_entry *e=map->entries[i];
        if(!e || !e->length || e->base>UINT64_MAX-e->length) return false;
        if(e->base<page+4096 && page<e->base+e->length && e->type!=LIMINE_MEMMAP_RESERVED) return false;
    }
    return true;
}
static bool audit_inherited(const struct pci_device *wifi) {
    uint64_t root=vmm_kernel_address_space(),pa=0;
    ssd_seen=ssd_stable=false;
    firmware_marker(false,"WIFI DMA 04  Reading inherited controller status\n");
    for(unsigned t=0;t<sizeof targets/sizeof targets[0];t++) {
        const struct audit_device *target=&targets[t];
        const struct pci_device *p=NULL;
        for(unsigned i=0;i<wifi_count;i++) if(wifi_before[i].rid==target->rid) p=pci_device_at(i);
        struct wifi_peer q;
        unsigned b=target->slot;
        if(!wifi_peer_read(p,&q) || q.rid!=target->rid || q.id!=target->id || q.class_rev!=target->cr ||
           q.header || pci_read_config32(p,0x2c)!=target->subsystem ||
           pci_read_config32(p,0x10+4*b)!=target->bar || p->bar[b]!=target->bar ||
           (!b && (p->bar[1] || pci_read_config32(p,0x14))) ||
           pci_read_config16(wifi,COMMAND)!=MEMORY) return false;
        unsigned pm,pending;
        bool caps=audit_power(p,&pm,&pending);
        if(!caps) {pm=4;pending=2;}
        console_printf("bcm43602-engine: rid=%u command=%u power=%u pending=%u\n",
            (uint64_t)q.rid,(uint64_t)q.command,(uint64_t)pm,(uint64_t)pending);
        /* Camera is PCI-only. Never map its BARs. */
        if(q.rid==0x200 || pm || !(q.command&MEMORY)) continue;
        uint64_t page=target->bar&~15u;
        if(!audit_resource(page) || !vmm_diagnostic_sole_kernel_root(root) ||
           vmm_virt_to_phys_in_space(root,aperture,&pa) ||
           !vmm_map_page_in_space(root,aperture,page,VMM_PAGE_CACHE_DISABLE|VMM_PAGE_NO_EXECUTE)) return false;
        bool ok=vmm_virt_to_phys_in_space(root,aperture,&pa) && pa==page;
        for(unsigned pass=0;ok && pass<2;pass++) {
            unsigned power,again;
            ok=(!pass || timer_delay_us(1000)) && pci_read_config16(wifi,COMMAND)==MEMORY &&
               pci_read_config16(p,COMMAND)==q.command && pci_read_config32(p,0x10+4*b)==target->bar &&
               audit_power(p,&power,&again) && !power && audit_sample(q.rid,pass);
        }
        bool clean=vmm_unmap_page_in_space(root,aperture,&pa) && pa==page &&
                   !vmm_virt_to_phys_in_space(root,aperture,&pa);
        console_printf("bcm43602-engine: rid=%u sampled=%u unmapped=%u\n",
                       (uint64_t)q.rid,(uint64_t)ok,(uint64_t)clean);
        if(!clean) return false;
        if(q.rid==0x400) {
            ssd_stable=ssd_stable && ok && pci_read_config16(p,COMMAND)==q.command &&
                       pci_read_config16(wifi,COMMAND)==MEMORY;
            console_printf("bcm43602-ssd: stable=%u wide=%u\n",(uint64_t)ssd_stable,
                           (uint64_t)(ssd_stable && ssd_first.wide));
            ssd_report();
            console_printf("bcm43602-pin: installed=%u\n",(uint64_t)ssd_pin(true));
        }
    }
    return pci_read_config16(wifi,COMMAND)==MEMORY && drained(wifi);
}
