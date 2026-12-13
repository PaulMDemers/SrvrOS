/* Disposable Q35 RAM only. Exercise the production CR3 checks, page walks,
 * guard and INVLPGs. Only this synthetic guest touches the test addresses. */
#define SRVROS_AIR_SPLIT
#include "../kernel/src/memory/vmm.c"
static uint64_t temp[512] __attribute__((aligned(4096)));
static const struct vmm_alias_ram ram={0x100000,0xf00000};
extern unsigned probe_byte(uint64_t);
void *pmm_phys_to_virt(uint64_t p) { return (void *)p; }
uint64_t pmm_hhdm_offset(void) { return AIR_LARGE_VA-AIR_LARGE_PA; }
bool pmm_frame_has_tag(uint64_t p,enum pmm_frame_tag tag) {
    if(p==(uint64_t)temp)return tag==PMM_FRAME_DMA;
    return tag==PMM_FRAME_RESERVED && p>=AIR_OPREGION_START && p<AIR_OPREGION_START+12288;
}
static void finish(unsigned n) {
    __asm__ volatile("outb %0,$0xf4"::"a"((unsigned char)n));
    for(;;)__asm__ volatile("hlt");
}
static void observe(bool holes) {
    for(unsigned i=0;i<512;i++) {
        unsigned expected=holes && i>=259 && i<262 ? 256 : 0;
        if(probe_byte(AIR_LARGE_VA+i*4096ull)!=expected)finish(holes?42:43);
    }
}
static bool held(void *ctx) {
    struct vmm_reserved_guard g={0};
    struct vmm_alias_inventory inv;
    struct vmm_unmapped_detail d;
    const struct vmm_physical_span span={AIR_OPREGION_START,3};
    if(!vmm_reserved_guard_begin(&g,kernel_cr3,&span,1,39,&ram,1,&inv,&d))finish(44);
    const uint64_t ro=VMM_PAGE_NO_EXECUTE|VMM_PAGE_CACHE_DISABLE;
    const uint64_t rw=ro|VMM_PAGE_WRITABLE;
    const uint64_t va=AIR_SPLIT_BACKING;
    if(reserved_mutation_enter(RESERVED_MAP,kernel_cr3,va,AIR_OPREGION_START,ro) ||
       reserved_mutation_enter(RESERVED_MAP,kernel_cr3,va,0xc0800000,rw) ||
       reserved_mutation_enter(RESERVED_MAP,kernel_cr3,va,0xfed91000,rw) ||
       reserved_mutation_enter(RESERVED_MAP,kernel_cr3,AIR_SPLIT_EDP+17*4096,0xc0138000,ro) ||
       reserved_mutation_enter(RESERVED_REMOVE,kernel_cr3,AIR_LARGE_VA,0,0) ||
       reserved_mutation_enter(RESERVED_PROTECT,kernel_cr3,va,0,rw))finish(46);
    if(reserved_mutation_enter(RESERVED_MAP,kernel_cr3,va,0xfed90000,rw)!=(ctx!=NULL))finish(47);
    if(ctx) {
        reserved_mutation_leave();
        const uint64_t reads[]={0xc0045000,0xc0060000,0xc0070000,0xc0100000,0xc0800000,0xc0fff000,0xfed90000};
        for(unsigned i=0;i<sizeof reads/sizeof *reads;++i) {
            if(!reserved_mutation_enter(RESERVED_MAP,kernel_cr3,va,reads[i],ro))finish(48);
            reserved_mutation_leave();
            if(!reserved_mutation_enter(RESERVED_REMOVE,kernel_cr3,va,0,0))finish(48);
            reserved_mutation_leave();
        }
        const uint64_t samples[]={0xc000a000,0xc0138000,0xc0ffd000,0xc0808000,0xc0809000,
                                 0xc080a000,0xc080b000,0xc0100000,0xc0071000,0xc0072000,0xc0ffe000,0xc0fff000,0xc0880000};
        if(reserved_mutation_enter(RESERVED_MAP,kernel_cr3,AIR_SPLIT_EDP+29*4096,0xc0880000,rw) ||
           reserved_mutation_enter(RESERVED_MAP,kernel_cr3,AIR_SPLIT_EDP+29*4096,0xc0881000,ro) ||
           reserved_mutation_enter(RESERVED_MAP,kernel_cr3,AIR_SPLIT_EDP+30*4096,0xc0880000,ro))finish(49);
        for(unsigned i=0;i<sizeof samples/sizeof *samples;++i) {
            if(!reserved_mutation_enter(RESERVED_MAP,kernel_cr3,AIR_SPLIT_EDP+(17+i)*4096,samples[i],ro))finish(49);
            reserved_mutation_leave();
        }
    }
    observe(true);
    if(!vmm_reserved_guard_check(&g,&inv,&d) || !vmm_reserved_guard_close(&g,&inv,&d))finish(45);
    return ctx!=NULL;
}
void guest(void) {
    kernel_cr3=read_cr3();
    kernel_pml4=(void *)kernel_cr3;
    for(unsigned i=0;i<2;i++) {
        struct air_split_report r={0};
        observe(false);
        bool ok=air_mailbox_split(&r,kernel_cr3,(uint64_t)temp,&ram,1,i!=0,held,i?&r:NULL);
        if(ok!=!!i || r.step!=7 || r.retained || r.invalidations!=1030)finish(10+r.step);
        observe(false);
    }
    finish(50);
}
