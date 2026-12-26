#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#define BCM43602_HOST_TEST
#include "../kernel/src/drivers/bcm43602_probe.c"

static struct pci_device dev,bridge={.device=28,.function=2,.vendor_id=0x8086,
    .device_id=0x9c94,.class_code=6,.subclass=4,.revision=0xe3,.header_type=129};
static unsigned bridge_command=6,peer_reports,peer_ok,peer_late;
static enum { IDLE, TRANSLATING, BAD_DMAR, WRONG_PORT, BAD_RESOURCE, TORN, ROOT_CHANGE,
              STUCK_MASTER, MAP_ERROR, UNMAP_ERROR, BAD_CAPABILITY, EXTRA_CHILD } isolation_fault;
static bool observing,testing_ranges;
static unsigned reg_reads,unit_maps;
static uint8_t dmar[]={
    0x44,0x4d,0x41,0x52,0x88,0x00,0x00,0x00,0x01,0x76,0x41,0x50,
    0x50,0x4c,0x45,0x20,0x42,0x44,0x57,0x20,0x00,0x00,0x00,0x00,
    0x01,0x00,0x00,0x00,0x49,0x4e,0x54,0x4c,0x01,0x00,0x00,0x00,
    0x26,0x03,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x18,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0xd9,0xfe,
    0x00,0x00,0x00,0x00,0x01,0x08,0x00,0x00,0x00,0x00,0x02,0x00,
    0x00,0x00,0x20,0x00,0x01,0x00,0x00,0x00,0x00,0x10,0xd9,0xfe,
    0x00,0x00,0x00,0x00,0x03,0x08,0x00,0x00,0x02,0xf0,0x1f,0x00,
    0x04,0x08,0x00,0x00,0x00,0xf0,0x0f,0x00,0x01,0x00,0x20,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x80,0x8b,0x00,0x00,0x00,0x00,
    0xff,0xff,0xff,0x8f,0x00,0x00,0x00,0x00,0x01,0x08,0x00,0x00,
    0x00,0x00,0x02,0x00,
};
static struct acpi_table_info table={.signature="DMAR",.physical_address=0x8000,.length=sizeof dmar};
uint64_t acpi_table_count(void){return 1;}
const struct acpi_table_info *acpi_table_at(uint64_t i){assert(i==0);return &table;}
volatile struct limine_memmap_request memmap_request;
static uint32_t cfg[64],chip,rom;
static unsigned writes,reads,io,held,wrapper_writes;
static bool mapped,success,layout;
static bool wifi_register(void *ctx,uint32_t off,uint32_t *out){
    assert(mapped && observing && (uintptr_t)ctx==aperture && cfg[1]==MEMORY);
    reg_reads++;
#ifdef PRO121_VTD_PAIR
    extern uint32_t pair_test_register(uint32_t off);
    *out=pair_test_register(off);
    return true;
#endif
    switch(off){
        case 0:*out=isolation_fault==BAD_CAPABILITY?0:16;break;
        case 8:*out=0x20660462;break;
        case 12:*out=0xd2008c;break;
        case 16:*out=0xf010da;break;
        case 20:case 36:*out=0;break;
        case 28:*out=isolation_fault==TRANSLATING || (isolation_fault==TORN && reg_reads==12)?0xc0000000:0;break;
        case 32:*out=isolation_fault==TRANSLATING || (isolation_fault==ROOT_CHANGE && reg_reads>12)?0x1000:0;break;
        default:assert(0);
    }
    return true;
}
static uint32_t fixture[81],bank,selects;
static enum { OK, WRONG_HOST, OCCUPIED, FAIL_MAP, BAD_WINDOW, NO_END, BAD_RESTORE, PENDING, BAD_CAP, BAD_INDEX, BAD_INFO, UNSTABLE, WRONG_SIZE, BANK_RESTORE, BAD_MAP, RUNNING, BUSY, FOREIGN, NO_HALT, NO_RELEASE, NO_RESET, PARTIAL, CORRUPT, TIMEOUT, OUTSIDE, BAD_VERSION, MOVED, BAD_RING, BAD_PDA, TCM_LEAK } fault;
static unsigned pages,polls,strobes,mail_polls,sends,clears;
static enum { MAIL_OK, NO_ACK, FW_HALT, STALE, HOST_DMA, ALIAS, SHORT_TABLE, TOO_MANY,
              OUT_OF_RANGE, RELOCATED, MOVING, NONEMPTY, DMA_INDEX, LOST_FENCE } scenario;
static bool test_mail,allocated,freed;
static enum { NORMAL, NO_ALLOC, ECHO, STUCK, GUARD, INDEX, NO_D3, LATE_DMA, DATA } trial;
static _Alignas(4096) uint8_t pool[4*4096];
#define TEST_PA 0x100100000ULL
uint64_t pmm_alloc_frames_tagged(uint64_t n,enum pmm_frame_tag t){
    assert(!allocated && n==4 && t==PMM_FRAME_DMA && cfg[1]==0x402);
    if(trial==NO_ALLOC)return 0;
    allocated=true;return TEST_PA;
}
void *pmm_phys_to_virt(uint64_t pa){if(observing){assert(pa==0x8000);return dmar;}assert(pa==TEST_PA);return pool;}
bool pmm_frames_have_tag(uint64_t pa,uint64_t n,enum pmm_frame_tag t){
    if(testing_ranges)return pa!=0xdead000 && n && t==PMM_FRAME_DMA;
    assert(pa==TEST_PA && allocated && n==4);
    return t==(freed?PMM_FRAME_FREE:PMM_FRAME_DMA);
}
void pmm_free_frame_range(uint64_t pa,uint64_t n){
    assert(pmm_frames_have_tag(pa,n,PMM_FRAME_DMA) && cfg[1]==0x402 && !pages && clears);
    for(unsigned i=0;i<sizeof pool;i++)assert(!pool[i]);
    freed=true;
}
enum { SH=0x1de30c, HTOD=0x269ff8, DTOH=0x269ffc, RI=0x269b88, DESC=0x269bc0 };
static void publish_interface(void);
static uint32_t memory[RAM_END/4],cores[3][1024];
static uint8_t firmware[FW_BYTES];
static bool startup,copy_only;
static struct initramfs_file file={.data=firmware,.size=FW_BYTES};
const struct initramfs_file *initramfs_find(const char *path){
    assert(!strcmp(path,"/firmware/brcmfmac43602-pcie.bin"));return &file;
}
static uint32_t tcm_read(uint32_t off){
    assert(!cores[0][RESET_WORD] && !cores[2][RESET_WORD]);
    assert(startup && pages==241 && ram_address(off,0));
    if(fault==CORRUPT && off==RAM_BASE+4)return 1;
    return memory[off/4];
}
static void tcm_write(uint32_t off,uint32_t value){
    if(test_mail && cores[0][IOCTL_WORD]==CLOCK){
        assert(cfg[1]==0x402 && !cores[0][RESET_WORD]);
        if(off>=DESC && off<DESC+80){
            unsigned slot=(off-DESC)/16,word=off%16;
            assert(allocated && !freed && (slot==0 || slot==2) && word && !sends);
            if(value){
                if(word==4)assert(value==((slot?24u:40u)<<16|64));
                if(word==8)assert(value==(slot?0x101040:0x100040));
                if(word==12)assert(value==1);
                if(trial==ECHO && word==8)value++;
                if(trial==GUARD)pool[sizeof pool-1]=0;
                if(trial==DATA)pool[3*4096+64]=1;
                if(trial==INDEX)memory[0x269e90/4]=1;
            }else if(trial==STUCK && word==4)return;
        }
        else if(off==HTOD){
            if(allocated){
                for(unsigned i=0;i<20;i++)assert(!memory[DESC/4+i]);
                if(trial==LATE_DMA)cfg[0xb4/4]|=0x200000;
            }assert(value==1 && !sends);sends++;}
        else {assert(off==DTOH && !value && memory[off/4]==1);clears++;}
        memory[off/4]=value;return;
    }
    assert(!cores[0][RESET_WORD] && !cores[2][RESET_WORD] && cores[0][IOCTL_WORD]==(HALT|CLOCK));
    if(copy_only)assert(off);
    assert(startup && pages==241 && (!off || ram_address(off,0)));
    assert(!(cfg[1]&MASTER));
    memory[off/4]=value;
}
static unsigned core_index(void){
    switch(cfg[WINDOW/4]){
    case CR4_WRAP:return 0;
    case D11_WRAP:return 1;
    case MEM_WRAP:return 2;
    default:assert(0);return 0;
    }
}
static struct pci_device engines[4];
static unsigned audit_mode,mmio_maps;
static uint32_t audit_regs[1024];
static uint64_t audit_pa;

uint64_t pmm_tagged_frames(enum pmm_frame_tag tag){assert(tag==PMM_FRAME_DMA);return 210;}
bool pro121_xhci_pages(pro121_dma_visit visit){return visit(0x100000,21);}
bool pro121_hda_pages(pro121_dma_visit visit){return visit(0x200000,1) && visit(0x300000,188);}
static void reset(void) {
    dev=(struct pci_device){.bus=3,.vendor_id=0x14e4,.device_id=0x43ba,.revision=1,
        .class_code=2,.subclass=0x80,.bar={BAR0|4,0,BAR2|4,0}};
    memset(cfg,0,sizeof cfg);
    cfg[0]=0x43ba14e4;cfg[1]=MASTER;cfg[2]=0x02800001;cfg[11]=0x0133106b;
    cfg[0x34/4]=0x48;cfg[0x48/4]=1;cfg[0xac/4]=0x10;
    memcpy(cfg+4,dev.bar,16);
    chip=0x10010000|43602;rom=0x1810a000;writes=reads=0;fault=OK;
    mapped=success=layout=false;bank=2;selects=io=wrapper_writes=0;held=1;
}
uint64_t pci_device_count(void){return observing?(isolation_fault==EXTRA_CHILD?3:2):1;}
const struct pci_device *pci_device_at(uint64_t i){if(audit_mode && i<4)return &engines[i];if(observing && i==1)return &bridge;assert(!i || i==2);return &dev;}
bool laptop_pro121_identity(void){return fault!=WRONG_HOST;}
uint32_t pci_read_config32(const struct pci_device *d,uint8_t o){
    if(audit_mode && d!=&dev) {
        unsigned i=d-engines;
        assert(i<4);
        switch(o) {
            case 0:return targets[i].id;
            case 4:return 6;
            case 6:return 16;
            case 8:return targets[i].cr;
            case 14:case 0x14:return 0;
            case 0x10:case 0x24:return targets[i].bar;
            case 0x2c:return targets[i].subsystem;
            case 0x34:return 0x40;
            case 0x40:return audit_mode==3?0x4001:0x5001;
            case 0x44:return audit_mode==2?3:0;
            case 0x50:return 16;
            case 0x5a:return 0x20;
            default:assert(0);
        }
    }
    if(observing && d==&bridge) {
        switch(o){
            case 0:return 0x9c948086;
            case 4:return bridge_command;
            case 14:return 129;
            case 8:return 0x060400e3;
            case 0x18:return isolation_fault==WRONG_PORT?0x040300:0x030300;
            default:assert(0);
        }
    }
    assert(d==&dev);return cfg[o/4]>>(8*(o%4));}
uint16_t pci_read_config16(const struct pci_device *d,uint8_t o){
    if(o==0xb6 && fault==PENDING)return 0x20;
    return pci_read_config32(d,o);
}
uint8_t pci_read_config8(const struct pci_device *d,uint8_t o){return pci_read_config32(d,o);}
void pci_write_config16(const struct pci_device *d,uint8_t o,uint16_t v){
    assert(d==&dev && o==COMMAND && !(v&MASTER));writes++;if(!observing || isolation_fault!=STUCK_MASTER)cfg[1]=v;
}
void pci_write_config32(const struct pci_device *d,uint8_t o,uint32_t v){
    if(o==SBMBX){
        assert(test_mail && d==&dev && v==1 && sends==1 && cfg[1]==0x402);
        strobes++;return;
    }
    assert(d==&dev && o==WINDOW && mapped && cfg[1]==(startup && !(test_mail && scenario==LOST_FENCE && polls)?0x402:MEMORY));writes++;
    if((fault==BAD_WINDOW && v==CHIPCOMMON) || (fault==BAD_RESTORE && !v))return;
    cfg[o/4]=v;
}
bool timer_reference_ready(void){return true;}
static void publish_interface(void){
    uint32_t *w=&memory[RI/4];
    memory[LAST/4]=SH;
    memory[SH/4]=scenario==DMA_INDEX?0x30005:0x20005;
    memory[SH/4+10]=scenario==RELOCATED?HTOD-4:HTOD;
    memory[SH/4+11]=DTOH;memory[SH/4+12]=RI;
    w[0]=DESC;w[1]=0x269e90;w[2]=0x269f38;w[3]=0x269fe0;w[4]=0x269fec;w[13]=42;
    if(scenario==STALE)memory[DTOH/4]=1;
    if(scenario==HOST_DMA)memory[DESC/4+2]=1;
    if(scenario==ALIAS)w[2]=HTOD;
    if(scenario==SHORT_TABLE)w[13]=1;
    if(scenario==TOO_MANY)w[13]=515;
    if(scenario==OUT_OF_RANGE)w[0]=0xfffffff0;
    if(scenario==NONEMPTY)memory[w[3]/4]=1;
}
bool timer_delay_us(uint64_t us){
    if(audit_mode){assert(us==1000);return true;}
    if(observing){assert(us==20000);return true;}
    if(test_mail && us==10000){
        assert(strobes==2);mail_polls++;
        if(scenario!=NO_ACK && mail_polls==2){
            memory[HTOD/4]=0;
            memory[DTOH/4]=scenario==FW_HALT?0x10000000:1;
        }
        return true;
    }
    if(us==50000){
        assert(startup && !cores[0][RESET_WORD] && cores[0][IOCTL_WORD]==CLOCK);
        assert(memory[0]==0xb840f180 && memory[RAM_BASE/4]==memory[0]);
        assert(memory[(RAM_BASE+FW_BYTES-1)/4]==0x55);
        polls++;
        if(test_mail){publish_interface();return true;}
        if(fault!=TIMEOUT){
            uint32_t ptr=0x230000;
            memory[LAST/4]=fault==OUTSIDE?0xfffffffc:ptr;
            memory[ptr/4]=fault==BAD_VERSION?8:5;
            memory[ptr/4+10]=ptr+128;memory[ptr/4+11]=ptr+132;
            memory[ptr/4+12]=fault==BAD_RING?LAST:ptr+256;
        }
    }else if(us==1000){
        if(test_mail && scenario==MOVING)memory[DESC/4]++;
        if(test_mail && scenario==LOST_FENCE)cfg[1]=MEMORY;
        if(fault==MOVED)memory[LAST/4]+=4;
    }else assert(us==10 || us==20 || us==50);
    return true;}
uint64_t vmm_kernel_address_space(void){return 1;}
bool vmm_diagnostic_sole_kernel_root(uint64_t r){return r==1;}
bool vmm_virt_to_phys_in_space(uint64_t r,uint64_t a,uint64_t *p){
    if(audit_mode){assert(r==1 && a==aperture);*p=audit_pa;return mapped;}
    if(observing){assert(r==1 && a==aperture);*p=INTEL_DMA_AIR_PEER_UNIT;return mapped;}
    if(startup && a==tcm+page_offset(pages))return false;
    assert(r==1 && a==aperture && p);return fault==OCCUPIED;
}
bool vmm_map_page_in_space(uint64_t r,uint64_t a,uint64_t p,uint64_t f){
    if(audit_mode) {
        assert(!mapped && r==1 && a==aperture && mmio_maps<3 && p==(targets[mmio_maps].bar&~15u));
        assert(f==(VMM_PAGE_NO_EXECUTE|VMM_PAGE_CACHE_DISABLE));
        memset(audit_regs,0,sizeof audit_regs);
        if(mmio_maps==0)audit_regs[0]=0x01000020;
        if(mmio_maps==1)audit_regs[0]=0x4401;
        if(mmio_maps==2){
            audit_regs[1]=1u<<31;audit_regs[3]=1;
            audit_regs[0x100/4]=0x100000;audit_regs[0x108/4]=0x200000;
            audit_regs[0x118/4]=0xc011;
        }
        if(audit_mode==4)audit_regs[0]=UINT32_MAX;
        mmio_maps++;audit_pa=p;return mapped=true;
    }
    if(observing){
        assert(!mapped && r==1 && a==aperture && p==INTEL_DMA_AIR_PEER_UNIT && cfg[1]==MEMORY);
#ifdef PRO121_VTD_PAIR
        assert(f==(VMM_PAGE_NO_EXECUTE|VMM_PAGE_CACHE_DISABLE|VMM_PAGE_WRITE_THROUGH));
#else
        assert(f==(VMM_PAGE_NO_EXECUTE|VMM_PAGE_CACHE_DISABLE));
#endif
        unit_maps++;
        return mapped=isolation_fault!=MAP_ERROR;
    }
    if(startup && a>=tcm){
        assert(a==tcm+page_offset(pages) && p==BAR2+page_offset(pages) && pages<241);
        assert(f==(VMM_PAGE_NO_EXECUTE|VMM_PAGE_CACHE_DISABLE|VMM_PAGE_WRITABLE));
        if(fault==PARTIAL && pages==42)return false;
        pages++;return true;
    }
    assert(r==1 && a==aperture && p==BAR0 && f==(VMM_PAGE_NO_EXECUTE|VMM_PAGE_CACHE_DISABLE|(layout?VMM_PAGE_WRITABLE:0)));
    return mapped=fault!=FAIL_MAP;
}
bool vmm_unmap_page_in_space(uint64_t r,uint64_t a,uint64_t *p){
    if(audit_mode) {
        assert(mapped && r==1 && a==aperture);*p=audit_pa;mapped=false;return audit_mode!=5;
    }
    if(observing){
        assert(r==1 && a==aperture && mapped);*p=INTEL_DMA_AIR_PEER_UNIT;
        mapped=isolation_fault==UNMAP_ERROR;return !mapped;
    }
    if(startup && a>=tcm){
        assert(pages && a==tcm+page_offset(pages-1));
        *p=BAR2+page_offset(--pages);return fault!=TCM_LEAK;
    }
    assert(r==1 && a==aperture && mapped);*p=BAR0;mapped=false;return true;
}
static void wrapper_write(unsigned index,uint32_t value){
    if(startup){
        if(copy_only)assert(cfg[WINDOW/4]!=MEM_WRAP);
        if(cfg[WINDOW/4]==0x18002000){
            assert(index==BANK_PDA && !value && (bank==5 || bank==7));return;
        }
        assert(index==RESET_WORD || index==IOCTL_WORD);
        cores[core_index()][index]=value;return;
    }
    assert(layout && mapped && cfg[WINDOW/4]==CR4_WRAP && cfg[1]==(startup && !(test_mail && scenario==LOST_FENCE && polls)?0x402:MEMORY));
    wrapper_writes++;
    if(index==IOCTL_WORD){
        assert(held || (value&HALT));
        if(fault!=NO_HALT)io=value;
    }else{
        assert(index==RESET_WORD && value<=1 && io==(HALT|CLOCK|FORCE_CLOCK));
        if((!value && fault!=NO_RELEASE) || (value && fault!=NO_RESET)) held=value;
    }
}
static void bank_select(uint32_t index){
    if(startup){assert(index<8 && cfg[WINDOW/4]==0x18002000);bank=index;return;}
    if(wrapper_writes)assert(!held && io==(HALT|CLOCK));
    assert(layout && mapped && cfg[WINDOW/4]==0x18002000 && cfg[1]==(startup && !(test_mail && scenario==LOST_FENCE && polls)?0x402:MEMORY) && index<8);
    selects++;
    if((fault==BAD_INDEX && index==3) || (fault==BANK_RESTORE && selects==17))return;
    bank=index;
}
static uint32_t read_word(unsigned i){
    assert(mapped && i<4096/sizeof(uint32_t) && cfg[1]==(startup && !(test_mail && scenario==LOST_FENCE && polls)?0x402:MEMORY));reads++;
    if(startup){
        if(cfg[WINDOW/4]==0x18002000){
            if(i==16)return bank;
            if(i==17)return 0x108c0b;
            assert(i==BANK_PDA);return fault==BAD_PDA;
        }
        return cores[core_index()][i];
    }
    if(layout){
        if(cfg[WINDOW/4]==CR4_WRAP){
            if(i==IOCTL_WORD)return io;
            if(i==RESET_WORD)return held;
            assert(i==STATUS_WORD);return fault==BUSY;
        }
        if(cfg[WINDOW/4]==rom){
            assert(i<81);
            return fixture[i]^(fault==BAD_MAP && i==18);
        }
        if(cfg[WINDOW/4]==CHIPCOMMON && (i==1 || i==0x190/4))return 0x20;
        if(cfg[WINDOW/4]==0x18002000){
            if(i==1)return fault==BAD_CAP?0:0x44;
            if(i==16)return bank;
            assert(i==17);
            if(fault==BAD_INFO)return UINT32_MAX;
            if((fault==UNSTABLE && selects>8) || fault==WRONG_SIZE)return 0;
            return bank==7?0x23f:15;
        }
    }
    if(cfg[WINDOW/4]==CHIPCOMMON){assert(!i || i==63);return i?rom:chip;}
    assert(cfg[WINDOW/4]==rom);
    return i==2 && fault!=NO_END?15:1;
}
void console_write(const char *s){assert(strstr(s,"refused"));}
void console_printf(const char *s,...){
    if(observing && strstr(s,"bcm43602-peers:")){
        va_list args;va_start(args,s);
        assert(va_arg(args,uint64_t)==2);
        unsigned early=va_arg(args,uint64_t);
        peer_late=va_arg(args,uint64_t);
        peer_ok=va_arg(args,uint64_t);
        peer_ok&=va_arg(args,uint64_t);
        va_end(args);peer_reports++;
        if(peer_ok)assert(early==1);
    }
    if(observing && strstr(s,"observed=")){
        assert(strstr(s,"domain_verified=0 live_allowed=0"));
        va_list args;va_start(args,s);success=va_arg(args,uint64_t);va_end(args);
    }
    if(strstr(s,"captured=")){
        va_list args;va_start(args,s);success=va_arg(args,uint64_t);va_end(args);
    }
}
static void refused(void){bcm43602_inventory(false,false,false);assert(!writes && !reads && !mapped && !success);}
static void isolation_tests(void){
    struct limine_memmap_entry entry={.base=INTEL_DMA_AIR_PEER_UNIT,.length=4096},*entries[]={&entry};
    struct limine_memmap_response map={.entry_count=1,.entries=entries};
    memmap_request.response=&map;
    observing=true;
    for(isolation_fault=IDLE;isolation_fault<=EXTRA_CHILD;isolation_fault++){
        reset();cfg[1]=6;reg_reads=unit_maps=0;
        entry.type=isolation_fault==BAD_RESOURCE?LIMINE_MEMMAP_USABLE:LIMINE_MEMMAP_RESERVED;
        if(isolation_fault==BAD_DMAR)dmar[9]^=1;
        bcm43602_inventory(false,false,BCM43602_ISOLATION);
        if(isolation_fault==BAD_DMAR)dmar[9]^=1;
        assert(success==(isolation_fault==IDLE || isolation_fault==TRANSLATING));
        assert(writes==1 && !reads && !wrapper_writes && mapped==(isolation_fault==UNMAP_ERROR));
        assert(cfg[1]==(isolation_fault==STUCK_MASTER?6:2));
        if(success)assert(reg_reads==24 && unit_maps==1);
        if(isolation_fault==BAD_DMAR || isolation_fault==WRONG_PORT || isolation_fault==BAD_RESOURCE ||
           isolation_fault==EXTRA_CHILD || isolation_fault==STUCK_MASTER)assert(!reg_reads && !unit_maps);
    }
    struct limine_memmap_entry lo={.base=0xfed1c000,.length=0x4000,.type=LIMINE_MEMMAP_RESERVED};
    struct limine_memmap_entry hi={.base=0xffd70000,.length=0x30000,.type=LIMINE_MEMMAP_RESERVED};
    struct limine_memmap_entry *gap[]={&lo,&hi};
    map.entries=gap;map.entry_count=2;isolation_fault=IDLE;
    reset();cfg[1]=MEMORY;reg_reads=unit_maps=0;
    bcm43602_inventory(false,false,BCM43602_ISOLATION);
    assert(success && reg_reads==24 && unit_maps==1 && !mapped && !writes);
    for(unsigned i=0;i<4;i++){
        isolation_fault=IDLE;reset();cfg[1]=6;bridge_command=6;
        bcm43602_inventory(false,false,BCM43602_REQUESTERS);
        assert(success && wifi_count==2 && writes==1 && cfg[1]==2);
        if(i==0)bridge_command=2;
        if(i==1)isolation_fault=WRONG_PORT;
        if(i==2)cfg[1]=6;
        if(i==3)bridge_command=UINT16_MAX;
        bcm43602_requesters_after_drivers();
        bcm43602_requesters_after_drivers();
        assert(peer_reports==i+1 && peer_ok==(i==0) && !wifi_count && writes==1 && !mapped);
        if(!i)assert(!peer_late);
    }
    reset();cfg[1]=MEMORY;bridge_command=6;
    hi.length-=4096;success=false;reg_reads=unit_maps=0;
    bcm43602_inventory(false,false,BCM43602_ISOLATION);
    assert(!success && !reg_reads && !unit_maps && !writes);
    observing=false;memmap_request.response=NULL;
}
static unsigned pin_calls;
bool pmm_pin_boot_dma(uint64_t a,uint64_t b) {
    assert(a==4096 && b==8192);
    return ++pin_calls==2;
}
bool pmm_boot_dma_held(uint64_t a,uint64_t b) {
    return pin_calls==2 && a==4096 && b==8192;
}
static void ssd_tests(void) {
    uint32_t enabled=1u<<31,cap=enabled|(1u<<16),cmd=1u<<22;
    uint32_t *port=audit_regs+0x100/4;
    memset(audit_regs,0,sizeof audit_regs);
    port[0]=0x1000;port[1]=1;port[2]=0x2800;port[3]=2;
    wifi_untranslated=false;
    assert(!ssd_capture(0,cap,enabled,1,cmd));
    wifi_untranslated=true;
    assert(!ssd_capture(0,cap,enabled,3,cmd));
    assert(!ssd_capture(0,cap,0,1,cmd));
    assert(ssd_capture(0,cap,enabled,1,cmd) && ssd_capture(1,cap,enabled,1,cmd));
    assert(ssd_first.clb==0x100001000ull && ssd_first.fb==0x200002800ull && ssd_first.fis_bytes==256);
    port[2]+=256;
    assert(ssd_capture(0,cap,enabled,1,cmd));
    port[1]=2;
    assert(!ssd_capture(1,cap,enabled,1,cmd) && !ssd_stable);
    port[0x40/4]=1;
    assert(!ssd_capture(0,cap,enabled,1,cmd));
    port[2]=0x2000;
    assert(ssd_capture(0,cap,enabled,1,cmd) && ssd_first.fis_bytes==4096);
    port[1]=128;assert(!ssd_capture(0,cap,enabled,1,cmd));
    port[0]=0x1100;assert(!ssd_capture(0,0,enabled,1,0));
    port[0]=0;assert(!ssd_capture(0,0,enabled,1,0));
    port[0]=0x1400;assert(ssd_capture(0,0,enabled,1,0));
    assert(ssd_first.clb==0x1400 && ssd_first.fb==0x2000);
    struct limine_memmap_response *map=memmap_request.response;
    struct limine_memmap_entry *e=map->entries[0],*twice[]={e,e},**original=map->entries;
    assert(!ssd_pin(true));
    assert(ssd_capture(1,0,enabled,1,0));
    assert(!ssd_pin(true));
    e->length=8192;
    assert(!ssd_pin(true));
    e->type=LIMINE_MEMMAP_BOOTLOADER_RECLAIMABLE;
    ssd_first.fb=0x1800;
    assert(!ssd_pin(true) && !pin_calls);
    ssd_first.fb=0x2000;
    assert(!ssd_pin(true) && !ssd_pin(false));
    assert(ssd_pin(true) && ssd_pin(false));
    testing_ranges=true;
    audit_armed=true;
    assert(bcm43602_engine_fenced() && !bcm43602_exit_fenced());
    audit_owned();
    assert(!bcm43602_engine_fenced() && bcm43602_exit_fenced());
    cfg[1]|=MASTER;
    assert(!bcm43602_exit_fenced());
    cfg[1]=MEMORY;
    assert(bcm43602_exit_fenced());
    testing_ranges=false;
    e->length=4096;
    assert(!ssd_pin(false) && !bcm43602_exit_fenced());
    e->type=LIMINE_MEMMAP_USABLE;
    assert(ssd_region_for(4096).type==LIMINE_MEMMAP_USABLE);
    assert(ssd_region_for(8192).type==SSD_GAP);
    map->entry_count=2;map->entries=twice;
    assert(ssd_region_for(4096).type==SSD_MIXED);
    map->entry_count=1;map->entries=original;
    e->length=1024;assert(ssd_region_for(4096).type==SSD_MIXED);
    e->length=UINT64_MAX;assert(ssd_region_for(4096).type==SSD_UNKNOWN);
    e->length=4096;
}
static void engine_tests(void){
    testing_ranges=true;
    assert(audit_range(0x100000,3) && !audit_range(0x102000,1));
    assert(!audit_range(0xdead000,1) && !audit_range(0,1) && !audit_range(1,1));
    assert(!audit_range(0x800000,768) && !audit_range(1ull<<39,1));
    audit_owned();assert(!audit_count);
    testing_ranges=false;
    struct limine_memmap_entry e={.base=0x1000,.length=4096,.type=LIMINE_MEMMAP_USABLE},*entries[]={&e};
    struct limine_memmap_response map={.entry_count=1,.entries=entries};
    memmap_request.response=&map;
    uint64_t saved=aperture;
    aperture=(uintptr_t)audit_regs;
    reset();cfg[1]=MEMORY;wifi_count=4;
    for(unsigned i=0;i<4;i++){
        const struct audit_device *t=&targets[i];
        struct pci_device *p=&engines[i];
        p->bus=t->rid>>8;p->device=(t->rid>>3)&31;p->function=t->rid&7;
        p->vendor_id=t->id;p->device_id=t->id>>16;p->class_code=t->cr>>24;
        p->subclass=t->cr>>16;p->prog_if=t->cr>>8;p->revision=t->cr;
        p->bar[t->slot]=t->bar;wifi_before[i].rid=t->rid;
    }
    ssd_tests();
    testing_ranges=true;
    for(audit_mode=1;audit_mode<=5;audit_mode++){
        mmio_maps=0;
        assert(audit_inherited(&dev)==(audit_mode!=5));
        assert(mmio_maps==(audit_mode==2 || audit_mode==3?0:audit_mode==5?1:3));
        assert(!mapped && !writes && ssd_stable==(audit_mode==1));
        if(ssd_stable)audit_owned();
    }
    testing_ranges=false;
    e.base=0xc1800000;mmio_maps=0;
    assert(!audit_inherited(&dev) && !mmio_maps);
    audit_mode=0;wifi_count=0;aperture=saved;memmap_request.response=NULL;
}
int main(void){
    engine_tests();
    isolation_tests();
    reset();bcm43602_inventory(false,false,false);assert(success && reads==5 && !mapped && !cfg[1] && !cfg[WINDOW/4]);
    reset();cfg[1]=MEMORY;cfg[WINDOW/4]=0x18003000;bcm43602_inventory(false,false,false);
    assert(success && cfg[1]==(startup && !(test_mail && scenario==LOST_FENCE && polls)?0x402:MEMORY) && cfg[WINDOW/4]==0x18003000);
    reset();fault=WRONG_HOST;refused();
    reset();dev.device_id++;refused();
    reset();cfg[11]++;refused();
    reset();cfg[4]+=4096;refused();
    reset();cfg[0x4c/4]=3;refused();
    reset();cfg[WINDOW/4]=1;refused();
    reset();fault=OCCUPIED;refused();
    for(int i=FAIL_MAP;i<=PENDING;i++){
        reset();fault=i;bcm43602_inventory(false,false,false);
        assert(!success && !mapped && !cfg[1]);
        if(i!=BAD_RESTORE)assert(!cfg[WINDOW/4]);
        assert(reads==(i==NO_END?MAX_WORDS+2:i==BAD_RESTORE?5:0));
    }
    reset();chip++;bcm43602_inventory(false,false,false);assert(!success && reads==1 && !cfg[WINDOW/4]);
    reset();rom++;bcm43602_inventory(false,false,false);assert(!success && reads==2 && !cfg[WINDOW/4]);
    FILE *fp=fopen("tools/fixtures/bcm43602-pro121.txt","r");
    char line[256];unsigned count=0,index,value;
    assert(fp);
    while(fgets(line,sizeof line,fp)){
        if(sscanf(line,"bcm43602-rom: index=%u word=%x",&index,&value)==2){
            assert(index==count && count<81);fixture[count++]=value;
        }
    }
    fclose(fp);assert(count==81);
    for(int i=BAD_CAP-1;i<=BAD_MAP;i++){
        reset();layout=true;chip=0x1601aa52;rom=0x1810b000;
        if(i>=BAD_CAP)fault=i;
        bcm43602_inventory(true,false,false);
        assert(success==(fault==OK) && !mapped && !cfg[1] && !cfg[WINDOW/4]);
        assert((bank==2)==(fault!=BANK_RESTORE));
        if(fault==BAD_CAP || fault==BAD_MAP)assert(!selects);
        if(success)assert(selects==17);
    }
    int trials[]={OK,RUNNING,BUSY,FOREIGN,NO_HALT,NO_RELEASE,NO_RESET,BAD_CAP,BAD_INFO,BAD_MAP};
    for(unsigned i=0;i<sizeof trials/sizeof trials[0];i++){
        reset();layout=true;chip=0x1601aa52;rom=0x1810b000;fault=trials[i];
        if(fault==RUNNING)held=0;
        if(fault==FOREIGN)io=0x4000;
        bcm43602_inventory(false,true,false);
        assert(success==(fault==OK) && !mapped && !cfg[1] && !cfg[WINDOW/4]);
        if(fault==RUNNING || fault==FOREIGN || fault==BUSY || fault==BAD_MAP)
            assert(!wrapper_writes && !selects);
        else if(fault==NO_RESET)assert(!held && (io&HALT));
        else assert(held && !io && bank==2);
        if(fault==NO_HALT || fault==NO_RELEASE || fault==BAD_CAP)assert(!selects);
    }
    reset();bcm43602_inventory(false,false,BCM43602_START);assert(!writes && !reads && !success);
    firmware[0]=0x80;firmware[1]=0xf1;firmware[2]=0x40;firmware[3]=0xb8;firmware[FW_BYTES-1]=0x55;
    for(int i=PARTIAL-1;i<=TCM_LEAK;i++){
        reset();startup=layout=mapped=true;cfg[1]=0x402;polls=0;bank=0;
        memory[0]=memory[LAST/4]=0;
        memset(cores,0,sizeof cores);cores[0][IOCTL_WORD]=CLOCK|HALT;
        if(i>=PARTIAL)fault=i;
        assert(transfer_once(&dev,firmware,BCM43602_START)==(fault==OK));
        assert(!pages && !bank);
        assert(memory[0]==(polls?0xb840f180u:0));
        if(polls)assert(cores[2][RESET_WORD]);
        if(fault!=PARTIAL)assert(cores[0][RESET_WORD] && cores[1][RESET_WORD]);
        if(fault==TIMEOUT)assert(polls==100);
        if(fault==CORRUPT || fault==PARTIAL || fault==BAD_PDA)assert(!polls);
    }
    for(int i=PARTIAL-1;i<=TCM_LEAK;i++){
        reset();startup=layout=mapped=copy_only=true;cfg[1]=0x402;polls=0;bank=0;
        pages=1; /* No reset vector page in this profile. */
        memory[0]=memory[LAST/4]=0;
        memset(cores,0,sizeof cores);cores[0][IOCTL_WORD]=CLOCK|HALT;
        if(i>=PARTIAL)fault=i;
        bool expected=fault!=CORRUPT && fault!=PARTIAL && fault!=BAD_PDA && fault!=TCM_LEAK;
        assert(transfer_once(&dev,firmware,BCM43602_COPY)==expected);
        assert(pages==1 && !polls && !bank && !memory[0]);
        if(fault!=PARTIAL)assert(cores[0][RESET_WORD] && cores[1][RESET_WORD]);
    }
    for(scenario=MAIL_OK;scenario<=LOST_FENCE;scenario++){
        reset();test_mail=startup=layout=mapped=true;copy_only=false;
        cfg[1]=0x402;polls=bank=strobes=mail_polls=sends=clears=pages=0;
        memset(memory,0,sizeof memory);
        memset(cores,0,sizeof cores);cores[0][IOCTL_WORD]=CLOCK|HALT;
        assert(transfer_once(&dev,firmware,BCM43602_RINGS)==(scenario==MAIL_OK));
        assert(!pages && !bank && cores[0][RESET_WORD] && cores[1][RESET_WORD]);
        assert(!(cfg[1]&MASTER) && polls==1);
        assert(sends==(scenario<=FW_HALT) && strobes==2*sends);
        assert(clears==(scenario==MAIL_OK));
        if(scenario==NO_ACK)assert(mail_polls==100);
    }
    for(trial=NORMAL;trial<=DATA;trial++){
        reset();test_mail=startup=layout=mapped=true;copy_only=allocated=freed=false;
        scenario=trial==NO_D3?NO_ACK:MAIL_OK;
        cfg[1]=0x402;polls=bank=strobes=mail_polls=sends=clears=pages=0;
        memset(memory,0,sizeof memory);
        memset(cores,0,sizeof cores);cores[0][IOCTL_WORD]=CLOCK|HALT;
        assert(transfer_once(&dev,firmware,BCM43602_CONTROL)==(trial==NORMAL));
        assert(!pages && cores[0][RESET_WORD] && cores[1][RESET_WORD] && cores[2][RESET_WORD]);
        assert(cfg[1]==0x402 && freed==(trial==NORMAL) && allocated==(trial!=NO_ALLOC));
        assert(strobes==2*sends);
    }
    struct control_trial c={.pa=TEST_PA,.mem=pool};
    control_pack(&c);control_image(&c,true);
    uint8_t expected[80]={[0]=11,[4]=1,[8]=4,[16]=64,[17]=48,[18]=16,[20]=1,
        [40]=9,[44]=254,[45]=255,[48]=1,[52]=1,[54]=4,[56]=4,[64]=64,[65]=32,[66]=16,[68]=1};
    assert(!memcmp(pool+64,expected,sizeof expected));
    uint8_t *cq=pool+4096+64,*reply=pool+3*4096+64;
    cq[0]=12;cq[4]=1;cq[12]=4;cq[14]=1;cq[16]=1;reply[0]=2;reply[3]=0x80;
    bool pending=true;uint32_t v=0;
    for(unsigned i=0;i<20;i++){
        cq[i]^=1;
        assert(!control_complete(cq,24,NULL,4,&pending,&v) && pending && !v);
        cq[i]^=1;
    }
    assert(!control_complete(cq,23,NULL,4,&pending,&v));
    assert(!control_complete(cq,24,NULL,3,&pending,&v));
    assert(control_complete(cq,24,reply,4,&pending,&v) && v==0x80000002);
    assert(!control_complete(cq,24,NULL,4,&pending,&v));
    puts("BCM43602 inventory guard and cleanup checks passed");
    return 0;
}
