/* Linux host only, included after the actual VMM and Pro CPU fixture.
 * No MMIO dereference. Read generated words for the translated page only.
 * CHECKING blocks all ordinary mutations, including unrelated mappings.
 * This deliberately stronger barrier is unsuitable for a running desktop. */
#include "../kernel/diagnostics/pro121_efi_fixture.h"
enum { WINDOW_VA=0x3000, TABLE_PAGES=2048, TABLE_OFF=0x800000 };
static const uint64_t window_flags=VMM_PAGE_NO_EXECUTE|VMM_PAGE_CACHE_DISABLE;
static struct {
    uint64_t epoch,serial,translation;
    unsigned completed,invalidations;
    bool busy,injected;
    const char *fault;
} window;
static bool inject(const char *name) {
    if(strcmp(window.fault,name))return false;
    window.injected=true;
    return true;
}
static void inspect_invlpg(uint64_t address) {
    assert(address==WINDOW_VA && window.busy);
    ++window.invalidations;
    /* Simulate a stale CPU translation even after the leaf was cleared. */
    if(!tables[3][3] && window.completed==17 && inject("invalidate"))return;
    window.translation=tables[3][3];
}
static bool owner_live(void) {
    return reserved_guard_identity(&state.guard) && reserved_guard.epoch==window.epoch &&
        reserved_guard.state==VMM_GUARD_CHECKING && !reserved_mutations &&
        root==reserved_guard.root && read_cr3()==root && !(reserved_guard_flags()&512) &&
        (vmm_test_guard_cr0()&(1u<<16)) && alias_inventory_cr4()==reserved_guard.cr4 &&
        alias_inventory_efer()==reserved_guard.efer && !address_space_count && !address_space_occupancy;
}
/* Require the rest of the MMIO table to remain absent, even for a
 * different page or a huge alias. No reserved RAM tags for the GGTT. */
static bool absent_except(unsigned block) {
    struct vmm_physical_span q[2];
    unsigned n=0;
    if(block)q[n++]=(struct vmm_physical_span){ggtt,block};
    if(block+1<TABLE_PAGES)q[n++]=(struct vmm_physical_span){
        ggtt+(block+1)*4096ull,TABLE_PAGES-block-1};
    struct vmm_unmapped_detail why;
    return vmm_diagnostic_kernel_physical_unmapped(root,q,n,39,state.ram,state.count,&result,&why);
}
static bool vacant_window(void) {
    uint64_t physical;
    return owner_live() && !tables[3][3] && !window.translation &&
        !vmm_virt_to_phys_in_space(root,WINDOW_VA,&physical) &&
        absent_except(TABLE_PAGES) && owner_live();
}
static bool exact_leaf(uint64_t serial,unsigned block) {
    uint64_t physical;
    struct vmm_alias_span leaf={WINDOW_VA,ggtt+block*4096ull,1};
    return owner_live() && window.busy && serial==window.serial &&
        block==window.completed%TABLE_PAGES && window.translation==tables[3][3] &&
        window.translation==(leaf.physical|window_flags|VMM_PAGE_PRESENT) &&
        vmm_virt_to_phys_in_space(root,WINDOW_VA,&physical) && physical==leaf.physical &&
        vmm_diagnostic_readonly_register_aliases(root,&leaf,1,39,state.ram,state.count) &&
        absent_except(block) && owner_live();
}
static void competitors(uint64_t page) {
    struct vmm_unmapped_detail why;
    uint64_t old=42;
    assert(!vmm_map_page_in_space(root,0x5000,page,VMM_PAGE_WRITABLE));
    assert(!vmm_map_page_in_space(root,0x5000,0x500000,0)); /* global barrier */
    assert(!vmm_ensure_page_in_space(root,WINDOW_VA,page,window_flags));
    assert(!vmm_map_page_in_space(root,0x5000,data,VMM_PAGE_WRITABLE));
    assert(!vmm_map_page_in_space(root,0x5000,aperture,VMM_PAGE_WRITABLE));
    assert(!vmm_map_page_in_space(root,0x5000,ring_data,VMM_PAGE_WRITABLE));
    assert(!vmm_protect_page_in_space(root,WINDOW_VA,VMM_PAGE_WRITABLE));
    assert(!vmm_unmap_page_in_space(root,WINDOW_VA,&old) && old==42);
    assert(!vmm_reserved_guard_close(&state.guard,&result,&why) && why.walk.reason==VMM_ALIAS_BUSY);
}
static void corrupt_leaf(void) {
    if(inject("root"))test_cr3^=4096;
    if(inject("irq"))test_rflags|=512;
    if(inject("wp"))inspect_cr0=0;
    if(inject("epoch"))++state.guard.epoch;
    if(inject("writable"))tables[3][3]|=VMM_PAGE_WRITABLE;
    if(inject("user"))tables[3][3]|=VMM_PAGE_USER;
    if(inject("execute"))tables[3][3]&=~VMM_PAGE_NO_EXECUTE;
    if(inject("cache"))tables[3][3]^=VMM_PAGE_WRITE_THROUGH;
    if(inject("redirect"))tables[3][3]^=4096;
    if(inject("duplicate"))tables[3][4]=tables[3][3];
    if(inject("remote"))tables[3][4]=(ggtt+2047*4096ull)|3;
}
static bool window_words(unsigned off,unsigned n,uint32_t *out) {
    if(!out || window.busy || !vacant_window())return false;
    if(off<TABLE_OFF)return model_words(off,n,out);
    unsigned block=window.completed%TABLE_PAGES;
    if(n!=1024 || window.completed>=2*TABLE_PAGES || off!=TABLE_OFF+block*4096)return false;
    uint64_t page=ggtt+block*4096ull,old=0,serial=++window.serial;
    window.busy=true;
    competitors(page);
    /* Private VMM implementation only inside this host translation unit.
     * No public mapping exception, owner token or native entry point. */
    if(!vmm_map_page_in_space_impl(root,WINDOW_VA,page,window_flags) ||
       !exact_leaf(serial,block))return false;
    assert(!exact_leaf(serial-1,block) && !window_words(off,n,out));
    if(serial>TABLE_PAGES)assert(!exact_leaf(serial-TABLE_PAGES,block));
    competitors(page);
    uint32_t scratch[1024];
    unsigned mapped=TABLE_OFF+(unsigned)((window.translation&PAGE_MASK)-ggtt);
    if(!model_words(mapped,n,scratch))return false;
    if(window.completed==17)corrupt_leaf();
    if(!exact_leaf(serial,block))return false;
    if(window.completed==17 && inject("unmap"))tables[3][3]=0;
    if(!vmm_unmap_page_in_space_impl(root,WINDOW_VA,&old) || old!=page ||
       !vacant_window() || window.invalidations!=2*serial)return false;
    if(window.completed==4095 && inject("drift"))scratch[1022]^=2;
    memcpy(out,scratch,sizeof(scratch));
    ++window.completed;
    window.busy=false;
    return true;
}
static int inspection_case(const char *fault) {
    reset_cpu();
    with_ring=true;
    window.fault=fault;
    struct pro121_efi_expected x={.synthetic=true,.release=1,.nonce=44,.exited=55,
                                   .page=0x203000,.cpu=0,.smi=5};
    assert(pro121_collect(&model,&x));
    x.initial=x.live;
    memset(&x.live,0,sizeof(x.live));
    struct pro121_reader reader=model;
    reader.words=window_words;
    const struct vmm_physical_span backing[]={{data,4000},{data+4000*4096ull,160},{ring_data,16}};
    const struct vmm_physical_span image={aperture,4000},tail={aperture+4000*4096ull,160};
    uint64_t ring[16];
    for(unsigned i=0;i<16;i++)ring[i]=0xb0000000ull+(16111+i)*4096ull;
    if(inject("existing"))tables[3][4]=ggtt|3;
    if(inject("large"))tables[2][1]=ggtt|0x83;
    if(inject("occupied"))tables[3][3]=0x500003;
    struct vmm_unmapped_detail why;
    assert(vmm_reserved_guard_begin_dual_aperture_ports(&state.guard,root,backing,3,39,
        state.ram,state.count,image,tail,ring,16,&result,&why));
    assert(vmm_reserved_guard_check(&state.guard,&result,&why));
    window.epoch=state.guard.epoch;
    reserved_guard.state=VMM_GUARD_CHECKING;
    if(!strcmp(fault,"clean")) {
        uint32_t sentinel[1024]={42};
        assert(!window_words(TABLE_OFF+1,1024,sentinel));
        assert(!window_words(TABLE_OFF+4096,1024,sentinel));
        assert(!window_words(TABLE_OFF,1023,sentinel));
        assert(sentinel[0]==42 && !window.serial && !window.busy && vacant_window());
    }
    bool ok=vacant_window() && pro121_collect(&reader,&x) && !window.busy &&
        window.completed==4096 && vacant_window() && reserved_guard_observe(&result,&why) &&
        owner_live() && !memcmp(&x.initial,&x.live,sizeof(x.live));
    if(!ok) {
        reserved_guard.state=VMM_GUARD_FAULT;
        assert(window.injected && reserved_guard.owner==&state.guard);
        assert(!vmm_reserved_guard_close(&state.guard,&result,&why));
        assert(!vmm_map_page_in_space(root,0x5000,ggtt,VMM_PAGE_WRITABLE));
        assert(!vacant_window());
        if(!strcmp(fault,"drift"))assert(window.completed==4096 && !window.busy);
        else if(!strcmp(fault,"existing") || !strcmp(fault,"large") || !strcmp(fault,"occupied"))
            assert(!window.completed && !window.serial);
        else assert(window.completed==17 && window.busy && window.serial==18);
        if(!strcmp(fault,"invalidate"))assert(!tables[3][3] && window.translation);
        printf("Pro VMM retained %s after %u pages\n",fault,window.completed);
        return 0; /* Independent process per fault. Never recycle a failed guard. */
    }
    assert(!strcmp(fault,"clean") && window.invalidations==8192);
    reserved_guard.state=VMM_GUARD_ACTIVE;
    assert(vmm_reserved_guard_close(&state.guard,&result,&why) && !reserved_guard.owner);
    puts("Pro VMM PASS 4096 protected reads, 8192 host invalidation callbacks, both walks match");
    return 0;
}
