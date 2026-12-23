/* Standalone diagnostic Limine guest. Keep the private leaf operations local
 * to this translation unit, outside the normal kernel and host fixtures. */
#include <limine.h>
#include <srvros/latency.h>
#include "pro121_efi_fixture.h"
static bool window_permits(unsigned,uint64_t,uint64_t,uint64_t);
#define SRVROS_PRO121_WINDOW_VM
#ifdef SRVROS_PRO121_SCHEDULE_VM
#include <srvros/scheduler.h>
#include <srvros/timer.h>
#include <srvros/fpu.h>
static bool window_owner(void),window_root(unsigned,uint64_t);
extern bool window_pinned(uint64_t);
#define SRVROS_VMM_ALIAS_INVENTORY_FILE "../../diagnostics/pro121_schedule_inventory.inc"
#endif
#include "../src/memory/vmm.c"

extern volatile uint64_t limine_base_revision[];
extern volatile struct limine_memmap_request memmap_request;
extern volatile struct limine_hhdm_request hhdm_request;
extern void gdt_init(void),pro121_window_fault(void);
#ifdef SRVROS_PRO121_PAIR_VM
extern int pro121_absent_write(uint64_t);
#endif
extern int pro121_window_read(uint64_t),pro121_window_write(uint64_t);
extern int memcmp(const void *,const void *,size_t);
extern void *memset(void *,int,size_t);
static void trace(const char *s) {
    while(*s)__asm__ volatile("outb %0,$0xe9"::"a"(*s++));
}
static _Noreturn void stop(unsigned code,const char *s) {
    trace(s);
    __asm__ volatile("outl %0,$0xf4"::"a"(code));
    for(;;)__asm__ volatile("cli; hlt");
}
#define CHECK(x) do { if(!(x))stop(17,"FAIL " #x "\n"); } while(0)
void console_printf(const char *fmt,...){(void)fmt;}
void console_write(const char *s){trace(s);}
void halt_forever(void){stop(17,"halt\n");}
void latency_enter(enum latency_site s){(void)s;}
void latency_leave(enum latency_site s){(void)s;}

static uint32_t fw(unsigned selector,unsigned bytes) {
    __asm__ volatile("outw %w0,%w1"::"a"(selector),"d"(0x510));
    uint32_t value=0;
    for(unsigned i=0;i<bytes;i++) {
        uint8_t b;
        __asm__ volatile("inb %w1,%0":"=a"(b):"d"(0x511));
        value|=(uint32_t)b<<(8*i);
    }
    return value;
}
static uint32_t pci(unsigned off) {
    uint32_t v;
    __asm__ volatile("outl %0,%w1"::"a"(0x80002800u+off),"d"(0xcf8));
    __asm__ volatile("inl %w1,%0":"=a"(v):"d"(0xcfc));
    return v;
}
static uint64_t cr0(void) {
    uint64_t v;
    __asm__ volatile("mov %%cr0,%0":"=r"(v));
    return v;
}
static bool uc(void) {
    uint32_t lo,hi;
    __asm__ volatile("rdmsr":"=a"(lo),"=d"(hi):"c"(0x277));
    return !(lo>>24);
}
#ifdef SRVROS_PRO121_IPI_VM
#define IPI_VECTOR 0xe1
#define IPI_VA (SLOT-4096)
#define IPI_LEAF (0xfee00000ull|RO|VMM_PAGE_WRITABLE|1)
extern void pro121_ipi_entry(void);
#endif
static void exceptions(void) {
    static uint64_t idt[256][2] __attribute__((aligned(16)));
    struct __attribute__((packed)) {uint16_t limit;uint64_t address;} desc={sizeof(idt)-1,(uint64_t)idt};
    gdt_init();
    uint64_t addr=(uint64_t)pro121_window_fault;
    idt[14][0]=(addr&65535)|(8ull<<16)|(0x8eull<<40)|((addr&0xffff0000)<<32);
    idt[14][1]=addr>>32;
#ifdef SRVROS_PRO121_IPI_VM
    addr=(uint64_t)pro121_ipi_entry;
    idt[IPI_VECTOR][0]=(addr&65535)|(8ull<<16)|(0x8eull<<40)|((addr&0xffff0000)<<32);
    idt[IPI_VECTOR][1]=addr>>32;
#endif
    __asm__ volatile("lidt %0"::"m"(desc):"memory");
}

/* Reserve the PT next to the production xAPIC VA. The timer is only
 * mapped after the inspection and fault-probe phase has finished. */
#define SLOT 0xffffc000fee01000ull
#define OTHER (SLOT+4096)
#define RO (VMM_PAGE_NO_EXECUTE|VMM_PAGE_CACHE_DISABLE|VMM_PAGE_WRITE_THROUGH)
#define RW (VMM_PAGE_NO_EXECUTE|VMM_PAGE_WRITABLE)
static struct vmm_reserved_guard guard;
static struct vmm_alias_ram ram[VMM_ALIAS_RAM_LIMIT];
static struct vmm_alias_inventory inventory;
static struct vmm_unmapped_detail detail;
static unsigned count,bits,completed;
static uint64_t frames[4],serial;
#ifndef SRVROS_PRO121_SCHEDULE_VM
static uint64_t bar;
#endif
static uint64_t *tables[3],*top;
static uint32_t scratch[1024];
static bool window_permits(unsigned kind,uint64_t va,uint64_t pa,uint64_t flags) {
#ifdef SRVROS_PRO121_SCHEDULE_VM
    if(kind==RESERVED_SWITCH)return true;
#endif
    return va==OTHER && ((kind==RESERVED_MAP && pa==frames[3] && flags==RW) ||
           kind==RESERVED_REMOVE || (kind==RESERVED_PROTECT && flags==VMM_PAGE_NO_EXECUTE));
}
static void branch(uint64_t leaf) {
    CHECK((*top&~32ull)==(frames[0]|3));
    for(unsigned j=0;j<3;j++) {
        CHECK(pmm_frame_has_tag(frames[j],PMM_FRAME_PAGE_TABLE));
        for(unsigned i=0;i<512;i++) {
            uint64_t want=j<2 ? (i==(j?pd_index(SLOT):pdpt_index(SLOT)) ? frames[j+1]|3 : 0) : (i==1 ? leaf : 0);
#ifdef SRVROS_PRO121_IPI_VM
            if(j==2 && i==0){
                CHECK((tables[j][i]&~96ull)==IPI_LEAF);
                continue;
            }
#endif
            CHECK((tables[j][i]&~(want?32ull:0))==want);
        }
    }
}
static void prepare(void) {
    top=&kernel_pml4[pml4_index(SLOT)];
    CHECK(!*top && vmm_diagnostic_sole_kernel_root(kernel_cr3));
    for(unsigned j=0;j<4;j++) {
        frames[j]=pmm_alloc_frame_tagged(j<3?PMM_FRAME_PAGE_TABLE:PMM_FRAME_GENERAL);
        CHECK(frames[j]);
        if(j<3)tables[j]=memset(pmm_phys_to_virt(frames[j]),0,4096);
    }
    tables[0][pdpt_index(SLOT)]=frames[1]|3;
    tables[1][pd_index(SLOT)]=frames[2]|3;
    uint64_t empty=0;
    CHECK(__atomic_compare_exchange_n(top,&empty,frames[0]|3,false,__ATOMIC_SEQ_CST,__ATOMIC_SEQ_CST));
    invlpg(SLOT);
#ifdef SRVROS_PRO121_IPI_VM
    CHECK(vmm_map_page_in_space(kernel_cr3,IPI_VA,0xfee00000,RO|VMM_PAGE_WRITABLE));
#endif
    branch(0);
}
#ifdef SRVROS_PRO121_SMP_VM
static void flush_detached_branch(void);
#endif
#ifdef SRVROS_PRO121_COMBINED_VM
static void combined_detached(void);
#endif
static void release(void) {
    branch(0);
#ifdef SRVROS_PRO121_IPI_VM
    uint64_t pa;
    CHECK(vmm_unmap_page_in_space(kernel_cr3,IPI_VA,&pa) && pa==0xfee00000 && !tables[2][0]);
#endif
    uint64_t old=*top;
    CHECK(__atomic_compare_exchange_n(top,&old,0,false,__ATOMIC_SEQ_CST,__ATOMIC_SEQ_CST));
    invlpg(SLOT);
    invlpg(OTHER);
#ifdef SRVROS_PRO121_SMP_VM
    flush_detached_branch();
#endif
#ifdef SRVROS_PRO121_COMBINED_VM
    combined_detached();
#endif
    for(unsigned i=0;i<4;i++)pmm_free_frame(frames[i]);
    CHECK(!*top && vmm_diagnostic_sole_kernel_root(kernel_cr3));
}
struct request {
    struct vmm_reserved_guard *owner;
    uint64_t epoch,root,va,page,flags,sequence;
};
static struct request request(unsigned n) {
    return (struct request){&guard,guard.epoch,kernel_cr3,SLOT,bar+4096ull*n,RO,serial};
}
static bool valid(struct request r) {
#ifdef SRVROS_PRO121_SCHEDULE_VM
    if(!window_owner())return false;
#endif
    return reserved_guard_identity(r.owner) && r.epoch==guard.epoch &&
        r.root==kernel_cr3 && read_cr3()==r.root && r.va==SLOT && r.flags==RO &&
        r.sequence==serial && serial<4099 && !(r.page&4095) && r.page-bar<0x800000 &&
        reserved_guard.state==VMM_GUARD_ACTIVE && !reserved_mutations &&
        !(reserved_guard_flags()&512) && (cr0()&65536) && uc() &&
        alias_inventory_cr4()==reserved_guard.cr4 && alias_inventory_efer()==reserved_guard.efer;
}
static void unique(struct request r) {
    struct vmm_alias_span span={0,bar,2048};
    CHECK(valid(r) && reserved_guard.io_borrower==&serial);
    branch(r.page|RO|1);
    CHECK(vmm_kernel_mmio_pat3_matches(r.root,SLOT,r.page,bits,false));
    CHECK(alias_inventory_walk(r.root,&span,1,bits,ram,count,&inventory,NULL,ALIAS_PAGE_CENSUS,&detail));
    CHECK(inventory.matches[0]==1 && detail.virtual_base==SLOT && detail.bytes==4096 &&
          detail.physical==r.page && !detail.writable && !detail.user && detail.no_execute);
}
#ifdef SRVROS_PRO121_SCHEDULE_VM
static void blocked_switch(void),handoff(void);
#endif
#ifdef SRVROS_PRO121_SMP_VM
static bool inspect(struct request);
#include "pro121_smp_trial.inc"
#endif
#ifdef SRVROS_PRO121_PAIR_VM
static bool pair_scanning,pair_reading;
static void pair_context(void);
#endif
static bool inspect(struct request r) {
    if(!valid(r))return false;
#ifdef SRVROS_PRO121_PAIR_VM
    /* Keep the pair's exclusion pin between reads. Only the next page
     * of the two ordered sweeps may borrow the slot, without nesting. */
    if(pair_scanning) {
        if(pair_reading || serial!=completed+3 || r.page!=bar+4096ull*(completed%2048))return false;
        pair_context();
        pair_reading=true;
    } else
#endif
    if(reserved_guard.io_borrower)return false;
    branch(0);
    CHECK(vmm_reserved_guard_check(&guard,&inventory,&detail));
    reserved_guard.io_borrower=&serial;
    CHECK(vmm_map_page_in_space_impl(r.root,r.va,r.page,r.flags));
    unique(r);
    uint64_t old=0;
    if(!serial) {
#ifdef SRVROS_PRO121_SCHEDULE_VM
        blocked_switch();
#endif
        CHECK(!vmm_kernel_mmio_page_matches(r.root,SLOT,r.page,bits,false));
        CHECK(!inspect(r) && !vmm_reserved_guard_close(&guard,&inventory,&detail));
        CHECK(!vmm_unmap_page_in_space(r.root,SLOT,&old));
        CHECK(!vmm_protect_page_in_space(r.root,SLOT,RW));
        CHECK(!vmm_map_page_in_space(r.root,OTHER,bar,RO));
        CHECK(vmm_map_page_in_space(r.root,OTHER,frames[3],RW));
        *(volatile uint64_t *)OTHER=42;
        CHECK(vmm_protect_page_in_space(r.root,OTHER,VMM_PAGE_NO_EXECUTE));
        CHECK(*(volatile uint64_t *)OTHER==42);
        CHECK(vmm_unmap_page_in_space(r.root,OTHER,&old) && old==frames[3]);
        CHECK(pro121_window_write(SLOT)==1);
        unique(r);
    }
#ifdef SRVROS_PRO121_PAIR_VM
    if(serial)CHECK(pro121_window_write(SLOT)==1);
    if(pair_scanning && !completed)CHECK(!inspect(r) && !vmm_reserved_guard_close(&guard,&inventory,&detail));
#endif
    for(unsigned i=0;i<1024;i++)scratch[i]=((const volatile uint32_t *)SLOT)[i];
    unique(r);
#ifdef SRVROS_PRO121_SMP_VM
    remote_sample();
#endif
    CHECK(vmm_unmap_page_in_space_impl(r.root,SLOT,&old) && old==r.page);
    branch(0);
    CHECK(pro121_window_read(SLOT)==1);
#ifdef SRVROS_PRO121_PAIR_VM
    CHECK(pro121_absent_write(SLOT)==1);
#endif
#ifdef SRVROS_PRO121_SMP_VM
    remote_revoke();
#endif
    CHECK(vmm_reserved_guard_check(&guard,&inventory,&detail));
#ifdef SRVROS_PRO121_PAIR_VM
    if(pair_scanning) {
        pair_context();
        pair_reading=false;
    } else
#endif
    reserved_guard.io_borrower=NULL;
    ++serial;
    return true;
}
static bool words(unsigned off,unsigned n,uint32_t *out) {
    if(off<0x800000)return model_words(off,n,out);
    unsigned index=completed%2048;
    CHECK(completed<4096 && n==1024 && off==0x800000+4096*index);
    CHECK(inspect(request(index)));
    for(unsigned i=0;i<n;i++)out[i]=scratch[i];
    ++completed;
#ifdef SRVROS_PRO121_SCHEDULE_VM
    if(completed%512==0)handoff();
#endif
    return true;
}
static bool admit(struct vmm_reserved_guard *g) {
    return vmm_reserved_guard_begin_aperture(g,kernel_cr3,NULL,0,bits,ram,count,
          (struct vmm_physical_span){bar,2048},&inventory,&detail);
}
static void alias_test(void) {
    /* Install only our own conflicting leaf, and never read through it. */
    struct vmm_physical_span aperture={bar,2048};
    CHECK(vmm_diagnostic_kernel_physical_unmapped(kernel_cr3,&aperture,1,bits,ram,count,&inventory,&detail));
    struct vmm_reserved_guard rejected={0};
    uint64_t last=bar+0x7ff000,old=0;
    CHECK(vmm_map_page_in_space(kernel_cr3,OTHER,last,RO));
    CHECK(!admit(&rejected) && !reserved_guard.owner && detail.walk.reason==VMM_ALIAS_PRESENT &&
          detail.virtual_base==OTHER && detail.physical==last && detail.bytes==4096);
    CHECK(vmm_unmap_page_in_space(kernel_cr3,OTHER,&old) && old==last);
    branch(0);
    trace("PASS pre-existing alias refused and removed\n");
}
static void exercise(void) {
    struct vmm_reserved_guard copy=guard;
    struct request bad=request(0);
    bad.owner=&copy;
    CHECK(!inspect(bad));
    bad=request(0);bad.epoch++;CHECK(!inspect(bad));
    bad=request(0);bad.root+=4096;CHECK(!inspect(bad));
    bad=request(0);bad.va+=4096;CHECK(!inspect(bad));
    bad=request(0);bad.flags^=VMM_PAGE_CACHE_DISABLE;CHECK(!inspect(bad));
    CHECK(!inspect(request(2048)));
    CHECK(!vmm_map_page_in_space(kernel_cr3,SLOT,frames[3],RW));
    struct request first=request(0);
    CHECK(inspect(first) && scratch[0]==0x90001001 && !inspect(first));
    CHECK(inspect(request(1)) && scratch[0]==0x90201001);
    CHECK(inspect(request(0)) && scratch[0]==0x90001001);
    trace("PASS sentinels 0/1/0, guard refusals, RAM sibling, RO and absent faults\n");
}
#ifdef SRVROS_PRO121_SCHEDULE_VM
#include "pro121_schedule_trial.inc"
#endif
#ifdef SRVROS_PRO121_PAIR_VM
#include "pro121_pair_vm.inc"
#endif
_Noreturn void pro121_window_vm_start(void) {
    __asm__ volatile("cli");
    uint32_t a,b,c,d;
    alias_inventory_cpuid(1,&a,&b,&c,&d);
    CHECK((c>>31) && fw(0,4)==0x554d4551);
#if defined(SRVROS_PRO121_SMP_VM) || defined(SRVROS_PRO121_COMBINED_VM)
    if(fw(5,2)!=2 || b>>24)stop(18,"REFUSED cpu count\n");
#else
    if(fw(5,2)!=1)stop(18,"REFUSED cpu count\n");
#endif
    CHECK(LIMINE_BASE_REVISION_SUPPORTED(limine_base_revision));
    CHECK(pci(0)==0x11101af4 && (pci(0x18)&7)==4);
    bar=((uint64_t)pci(0x1c)<<32)|(pci(0x18)&~15u);
    CHECK(bar && !(bar&0x7fffff));
    CHECK(pci(4)&2);
    alias_inventory_cpuid(0x80000008,&a,&b,&c,&d);
    bits=a&255;
    CHECK(bits>=36 && bits<=52 && bar<=(1ull<<bits)-0x800000);
#if defined(SRVROS_PRO121_SMP_VM) || defined(SRVROS_PRO121_COMBINED_VM)
    trace("QEMU two CPUs, synthetic BAR found\n");
#else
    trace("QEMU single CPU, synthetic BAR found\n");
#endif
    uint64_t mode=alias_inventory_cr4()|0x600;
    __asm__ volatile("mov %0,%%cr4"::"r"(mode):"memory");
    uint64_t wp=(cr0()&~12ull)|65538;
    __asm__ volatile("mov %0,%%cr0"::"r"(wp):"memory");
    CHECK(uc() && (alias_inventory_efer()&2048));
    exceptions();
    trace("fault gates installed\n");
    struct limine_memmap_response *m=memmap_request.response;
    CHECK(m && m->entry_count<=4096 && hhdm_request.response);
    for(unsigned i=0;i<m->entry_count;i++) {
        struct limine_memmap_entry *e=m->entries[i];
        if(e->type!=LIMINE_MEMMAP_USABLE && e->type!=LIMINE_MEMMAP_ACPI_RECLAIMABLE &&
           e->type!=LIMINE_MEMMAP_ACPI_NVS && e->type!=LIMINE_MEMMAP_BOOTLOADER_RECLAIMABLE &&
           e->type!=LIMINE_MEMMAP_EXECUTABLE_AND_MODULES)continue;
        CHECK(count<VMM_ALIAS_RAM_LIMIT && e->length && e->length<=(1ull<<bits) &&
              e->base<=(1ull<<bits)-e->length && (e->base>=bar+0x800000 || e->base+e->length<=bar));
        ram[count++]=(struct vmm_alias_ram){e->base,e->length};
    }
    pmm_init(m,hhdm_request.response->offset);
    vmm_init();
#ifdef SRVROS_PRO121_SCHEDULE_VM
    CHECK(image_heap_start());
#endif
    uint64_t free=pmm_free_frames();
    prepare();
    trace("private branch ready\n");
    alias_test();
#ifdef SRVROS_PRO121_SCHEDULE_VM
    schedule_start();
#endif
#ifdef SRVROS_PRO121_PAIR_IPI_VM
    /* Retain a real, expired generation for the stale reply trial. */
    struct vmm_reserved_guard previous={0};
    CHECK(admit(&previous));
    peer.expired=previous.epoch;
    CHECK(peer.expired && vmm_reserved_guard_close(&previous,&inventory,&detail));
#endif
    CHECK(admit(&guard));
#ifdef SRVROS_PRO121_SMP_VM
    start_peer();
#endif
    exercise();
#ifdef SRVROS_PRO121_PAIR_VM
    pair_hide();
#endif
    struct pro121_efi_expected x={.synthetic=true,.nonce=1,.exited=2,.page=0x203000,.smi=5};
    CHECK(pro121_collect(&model,&x));
    x.initial=x.live;
    struct pro121_reader live=model;
    live.words=words;
    CHECK(pro121_collect(&live,&x) && completed==4096 && serial==4099);
#ifdef SRVROS_PRO121_PAIR_VM
    pair_restore();
#endif
    CHECK(vmm_reserved_guard_close(&guard,&inventory,&detail) && !reserved_guard.owner);
#ifdef SRVROS_PRO121_SCHEDULE_VM
    schedule_finish();
    timer_map();
#ifdef SRVROS_PRO121_COMBINED_VM
    combined_start();
#endif
    user_lifetime(false);
    user_lifetime(true);
#ifdef SRVROS_PRO121_COMBINED_VM
    combined_finish();
#endif
    timer_unmap();
#endif
#ifdef SRVROS_PRO121_PAIR_VM
    pair_free();
#endif
#ifdef SRVROS_PRO121_PAIR_IPI_VM
    pair_reuse();
#endif
#ifdef SRVROS_PRO121_SMP_VM
    peer_teardown();
#endif
    release();
    CHECK(free==pmm_free_frames() && !(reserved_guard_flags()&512) && read_cr3()==kernel_cr3);
    if(memcmp(&x.initial,&x.live,sizeof(x.live)))stop(18,"REFUSED digest after cleanup\n");
    stop(16,"PASS 2x2048 pages, 4099 revocations, cleanup, grants=0\n");
}
