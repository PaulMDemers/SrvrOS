#include <assert.h>
#include <stdio.h>
#include <string.h>
#define PRO112_HOST
#include "../kernel/diagnostics/pro112_display.c"

static struct pci_device gpu={.device=2,.vendor_id=0x8086,.device_id=0x0d26,.class_code=3,
    .revision=8,.bar={0xa0000004,0,0x9000000c}};
static struct limine_framebuffer fb={.address=(void *)0x90000000,.width=2880,.height=1800,.pitch=11776,
    .bpp=32,.memory_model=1,.red_mask_size=8,.red_mask_shift=16,.green_mask_size=8,.green_mask_shift=8,.blue_mask_size=8};
static struct limine_memmap_entry region={.base=BASE,.length=0x400000,.type=LIMINE_MEMMAP_RESERVED};
static struct limine_memmap_entry *entries[]={&region};
static struct limine_memmap_response map={.entries=entries,.entry_count=1};
static uint64_t slot[10],clock_us;
static unsigned reads,fail_map,fail_unmap,bad_reg,route,drift,fence_reads;
static bool board=true,off,wrong,stopped,frozen,skip;
bool display_profile_is_pro112_board(void){return board;}
bool timer_reference_ready(void){return true;}
uint64_t timer_monotonic_us(void){return clock_us+=frozen ? 0 : 5;}
uint64_t vmm_kernel_address_space(void){return 0x1000;}
uint64_t vmm_current_address_space(void){return 0x1000;}
const struct pci_device *pci_find_by_class(uint8_t c,uint8_t s){assert(c==3 && !s);return &gpu;}
uint32_t pci_read_config32(const struct pci_device *p,uint8_t reg) {
    assert(p==&gpu);
    switch(reg) {
    case 0:return 0x0d268086;
    case 4:return 0x100002;
    case 8:return 0x03000008;
    case 12:return 0;
    case 0x2c:return wrong ? 0x011a106b : 0x012e106b;
    case 0x34:return 0x40;
    case 0x40:return 0x30001;
    case 0x44:return off ? 3 : 0;
    default:assert(reg>=16 && reg<32);return p->bar[(reg-16)/4];
    }
}
bool vmm_virt_to_phys(uint64_t va,uint64_t *pa){*pa=va;return true;}
static unsigned index_of(uint64_t cr3,uint64_t va) {
    assert(cr3==0x1000 && va>=WINDOW && va<WINDOW+sizeof(slot)/sizeof(*slot)*4096 && !(va&4095));
    return (va-WINDOW)/4096;
}
bool vmm_virt_to_phys_in_space(uint64_t cr3,uint64_t va,uint64_t *pa) {
    *pa=slot[index_of(cr3,va)];return *pa!=0;
}
bool vmm_map_page_in_space(uint64_t cr3,uint64_t va,uint64_t pa,uint64_t flags) {
    unsigned i=index_of(cr3,va);
    assert(!slot[i] && pa==BASE+pages[i] && flags==(VMM_PAGE_CACHE_DISABLE|VMM_PAGE_NO_EXECUTE));
    if (i+1==fail_map) return false;
    slot[i]=pa;return true;
}
bool vmm_unmap_page_in_space(uint64_t cr3,uint64_t va,uint64_t *pa) {
    unsigned i=index_of(cr3,va);
    assert(slot[i]);
    if (i+1==fail_unmap) return false;
    *pa=slot[i];slot[i]=0;return true;
}
void console_printf(const char *fmt, ...){(void)fmt;}
uint32_t pro112_test_read(unsigned reg) {
    unsigned pipe=route ? route-4 : 0;
    unsigned base=0x70000+4096*pipe;
    reads++;
    for(unsigned i=0;i<10;i++) assert(slot[i]==BASE+pages[i]);
    if (bad_reg==reg) return UINT32_MAX;
    if (reg>=0x45400 && reg<=0x4540c) return 1u<<30;
    if (reg==0x6f400) return ENABLE|(route<<12);
    if (reg==0x7f008) return 0xc0000018;
    if (reg==0x6f000) return (3039u<<16)|2879;
    if (reg==0x6f00c || reg==0x6f010) return (1851u<<16)|1799;
    if (reg==0x6001c+4096*pipe) return (2879u<<16)|1799;
    if (reg==base+0x40) return stopped ? 1 : 0xfffffffeu+(skip?2:1)*(clock_us/16667);
    if (reg==base) return 1800;
    if (reg>=0x100000 && reg<0x100100 && !(reg&3)) {
        fence_reads++;
        if (reg==0x100000) return 1;
        if (reg==0x100004) return 0x01fff05b;
        return reg==drift && fence_reads>64 ? 1 : 0;
    }
    for(unsigned i=0;i<8;i++) if(reg==base+plane_regs[i])
        return i==0 ? 0x98004400 : i==2 ? 11776 : 0;
    assert(0);return 0;
}
static void run(const char *expected,unsigned mapped) {
    struct observation o={.gpu=&gpu,.cr3=0x1000};
    clock_us=reads=fence_reads=0;
    const char *result=observe(&o,&fb,&map);
    assert(!strcmp(result,expected) && o.mapped==mapped);
    if (!strcmp(result,"observed")) {
        assert(o.samples==2 && o.edges==5 && fence_reads==128);
        assert(o.edge[4].frame==3 && o.s[0].plane[2]==11776);
    }
    if (mapped<10) assert(!reads);
    assert(retire(&o)==!fail_unmap);
    for(unsigned i=0;i<10;i++)assert(!!slot[i]==(fail_unmap==i+1));
}
int main(void) {
    assert(intel_boot_select(INTEL_BOOT_OBSERVER));
    board=false;run("host",0);board=true;
    region.type=LIMINE_MEMMAP_USABLE;run("host",0);region.type=LIMINE_MEMMAP_RESERVED;
    wrong=true;run("identity",0);wrong=false;
    off=true;run("identity",0);off=false;
    for(fail_map=1;fail_map<=10;fail_map++)run("mapping",fail_map-1);
    fail_map=0;
    bad_reg=0x45400;run("well",10);
    bad_reg=0x701ac;run("plane",10);
    bad_reg=0x1000fc;run("fence",10);bad_reg=0;
    drift=0x1000fc;run("unstable",10);drift=0;
    stopped=true;run("clock",10);stopped=false;
    frozen=true;run("poll-limit",10);frozen=false;
    skip=true;run("frame-gap",10);skip=false;
    route=7;run("edp",10);
    for(route=4;route<=6;route++)run("observed",10);
    route=0;run("observed",10);
    fail_unmap=4;run("observed",10);
    puts("Pro11,2 display: identity, RO mappings, eDP A/B/C, fences, clock, wrap and cleanup passed");
}
