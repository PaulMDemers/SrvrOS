/* Exercise the Pro callbacks with synthetic pages. Never enter the privileged
 * boot wrapper. Link the real two-pass observers and display access lease. */
#include <assert.h>
#include <stdio.h>
#include <limine.h>
#include <srvros/intel_display_capture.h>
#include <srvros/intel_boot_claim.h>
#include <srvros/x86_cache.h>
#include <srvros/vmm.h>
#include <srvros/display_access.h>
#include <srvros/console.h>
#include <srvros/timer.h>

static uint32_t page[1024];
#define BACKING_VA ((uintptr_t)page)
static struct limine_memmap_entry nvs={.base=0x400000,.length=8192,.type=LIMINE_MEMMAP_ACPI_NVS};
static struct limine_memmap_entry *regions[]={&nvs,&nvs};
static struct limine_memmap_response map={.entries=regions,.entry_count=1};
static struct limine_memmap_request memmap_request={.response=&map};
static struct intel_capture_result panel={.mmio_base=0xc0000000};
static struct pci_device mock_gpu;
static bool fenced=true,alias,cache_error;
static unsigned maps,reads;
static uint64_t physical;
static bool fence(void){return fenced;}
struct adapter {uint64_t cr3;const struct pci_device *gpu;};
struct backing_adapter {
    struct adapter common;
    const struct intel_capture_result *panel;
    bool (*fenced)(void);
    bool mapped;
    uint64_t physical;
    unsigned page;
};
struct pro121_cpu {
    struct x86_cache_snapshot before;
    struct vmm_alias_ram ram[1];
    unsigned count;
};
static uint64_t now(void *ctx){(void)ctx;static uint64_t t;return ++t;}
static bool identity(struct adapter *a,struct intel_capture_identity *id) {
    assert(a->gpu==&mock_gpu);
    *id=(struct intel_capture_identity){.id=0x162b8086,.subsystem=0x013f106b,
        .class_rev=0x03000009,.firmware_match=1,.power_valid=1,.mmio_safe=1,
        .command=7,.bar={0xc0000004,0,0xb000000c,0}};
    return true;
}
static bool backing_read(struct backing_adapter *a,unsigned off,uint32_t *out) {
    assert(a->mapped && (off==0xa188 || off==0x130044));
    ++reads;*out=0;return true;
}
static bool backing_unmap(struct backing_adapter *a) {
    assert(a->mapped && physical==a->physical);
    a->mapped=false;physical=0;return true;
}
static bool lookup(uint64_t va,uint64_t *pa) {
    assert(va==BACKING_VA);*pa=physical;return physical!=0;
}
static bool mock_view(uint64_t va,uint64_t pa,uint64_t flags) {
    assert(va==BACKING_VA && !physical);
    assert(flags==(VMM_PAGE_NO_EXECUTE|(pa==nvs.base?0:VMM_PAGE_CACHE_DISABLE)));
    physical=pa;maps++;return true;
}
static bool policy(unsigned index,unsigned *m,unsigned *p,unsigned *e) {
    *m=*p=*e=index?0:6;return !cache_error;
}
#define intel_boot_check(client,dev) ((client)==INTEL_BOOT_OBSERVER && (dev)==&mock_gpu)
#define pci_read_config32(dev,off) ((dev)==&mock_gpu && (off)==0xfc?0x400000u:0x8000u)
#define vmm_current_address_space() 0x1000
#define vmm_diagnostic_sole_kernel_root(r) ((r)==0x1000)
#define vmm_virt_to_phys_in_space(r,va,pa) lookup(va,pa)
#define vmm_map_page_in_space(r,va,pa,f) mock_view(va,pa,f)
static bool foreign,user;
static unsigned pat;
#define vmm_diagnostic_kernel_physical_unmapped(r,s,n,b,ram,c,i,d) \
    ((void)(r),(void)(s),(void)(i),(d)->walk.reason=alias?VMM_ALIAS_PRESENT:0,!alias)
#define pmm_phys_to_virt(pa) (0xffff800000000000ull+(pa))
#define vmm_diagnostic_unique_kernel_aliases(r,s,n,b,ram,c,i,d) \
    (!foreign && (s)->physical==nvs.base && (s)->virtual_base==pmm_phys_to_virt(nvs.base))
#define vmm_diagnostic_kernel_alias(r,va,pa,n,b,l,d) \
    ((l)->pages=1,(l)->user=user,(l)->pat_index=pat,true)
#define x86_cache_snapshot(s,io) ((void)(s),(void)(io),true)
#define x86_cache_equal(x,y) true
#define x86_cache_page(s,pa,index,m,p,e) policy(index,m,p,e)
#define backing_range_reserved(pa,n) true
#define read_cpu NULL
#define read_msr NULL
static bool mock_muted,can_sync;
static unsigned sync_calls,attempts,refusals;
static bool mock_sync(void){sync_calls++;return !mock_muted && can_sync;}
static void mock_print(const char *format,...){(void)format;attempts++;}
#define console_framebuffer_muted() mock_muted
#define console_sync() mock_sync()
#define console_printf mock_print
#define console_write(message) ((void)(message),refusals++)
#include "../kernel/src/drivers/pro121_gt.inc"

int main(void) {
    (void)pro121_gt_audit;
    struct backing_adapter a={.common={0x1000,&mock_gpu},.panel=&panel,.fenced=fence};
    struct pro121_cpu cpu={0};
    struct pro121_gt g={.a=&a,.cpu=&cpu,.asls=0x400000,.swsci=0x8000};
    struct intel_gt_preflight_result gt;
    struct intel_fw_result fw;
    struct intel_gt_preflight_io io={&g,p121_gt_guard,p121_gt_endpoint,p121_gt_map,p121_gt_read,p121_gt_unmap,now};
    struct intel_fw_io fio={&g,p121_gt_guard,p121_fw_endpoint,p121_fw_map,p121_gt_read,p121_gt_unmap,now};
    assert(!intel_gt_preflight(&gt,&io));
    assert(!p121_gt_acquire(&g) && sync_calls==1);
    can_sync=true;
    assert(p121_gt_acquire(&g) && sync_calls==2);
    assert(display_access_release(&g.token,true));
    mock_muted=true;
    fenced=false;
    assert(!p121_gt_acquire(&g));
    fenced=true;
    assert(display_access_enter());
    assert(!p121_gt_acquire(&g));
    display_access_leave();
    assert(p121_gt_acquire(&g) && display_access_held(&g.token));
    assert(attempts==5 && refusals==3 && sync_calls==2 && mock_muted);
    assert(!p121_gt_map(&g,0x2000) && !p121_gt_map(&g,0x22000));
    fenced=false;assert(!intel_gt_preflight(&gt,&io));fenced=true;
    alias=true;assert(!intel_gt_preflight(&gt,&io));alias=false;
    cache_error=true;assert(!intel_gt_preflight(&gt,&io));cache_error=false;
    assert(!maps && !reads && intel_gt_preflight(&gt,&io));
    assert(maps==4 && g.retired==4 && reads==4 && !physical);
    g.firmware=true;
    nvs.type=LIMINE_MEMMAP_USABLE;assert(!intel_fw_observe(&fw,&fio));
    nvs.type=LIMINE_MEMMAP_ACPI_NVS;nvs.length=4096;assert(!intel_fw_observe(&fw,&fio));
    nvs.length=8192;map.entry_count=2;assert(!intel_fw_observe(&fw,&fio));map.entry_count=1;
    assert(maps==4 && !intel_fw_observe(&fw,&fio) && fw.status==IFW_REFUSED && !physical);
    page[0]=0x65746e49;page[1]=0x6172476c;page[2]=0x63696870;page[3]=0x6d654d73;
    page[4]=8;page[5]=2<<24;page[0x58/4]=7;page[0x304/4]=2;
    assert(intel_fw_observe(&fw,&fio) && fw.sample[1].words[12]==2);
    assert(fw.maps==2 && reads==4 && maps==7 && g.retired==7 && !physical);
    assert(g.view==1 && !g.refusal);
    alias=true;
    assert(!p121_fw_map(&g,nvs.base) && g.refusal==7);
    g.view=0;
    foreign=true;assert(!p121_fw_map(&g,nvs.base) && g.refusal==5);foreign=false;
    user=true;assert(!p121_fw_map(&g,nvs.base) && g.refusal==6);user=false;
    pat=2;assert(!p121_fw_map(&g,nvs.base) && g.refusal==6);pat=0;
    assert(intel_fw_observe(&fw,&fio) && g.view==2 && !g.refusal && g.retired==9 && maps==9);
    /* The wake adapter validates pages without calling p121_gt_view. */
    assert(p121_gt_page_ok(&g,nvs.base) && !g.refusal && g.view==2);
    alias=false;g.firmware=false;
    assert(p121_gt_page_ok(&g,0xc000a000) && !g.refusal && g.view==2);
    alias=true;g.firmware=true;
    assert(p121_fw_map(&g,nvs.base));
    uint32_t v;
    assert(!p121_gt_read(&g,0x204,&v) && !p121_gt_read(&g,0xa188,&v));
    fenced=false;assert(!p121_gt_read(&g,0x100,&v));
    assert(p121_gt_unmap(&g) && !physical && display_access_release(&g.token,true));
    puts("PASS Pro12,1 passive GT, quiet and verbose admission, firmware containment, allowlists, fence loss and retirement");
}
