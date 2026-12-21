/* Linux non-PIE fixture keeps the actual test tables below the 39-bit limit. */
#define _POSIX_C_SOURCE 200809L
#include <stdint.h>
#include <pthread.h>
#include <semaphore.h>
#include <signal.h>
#include <errno.h>
#include <time.h>
static void inspect_invlpg(uint64_t address);
#define SRVROS_VMM_ALIAS_INVENTORY_FILE "../../../tools/pro121_alias_roots.inc"
#define SRVROS_VMM_TEST_INSPECTION
#define SRVROS_VMM_TEST_INVLPG inspect_invlpg
#define SRVROS_VMM_ALIAS_FIXTURE_MAIN inventory_regression
#include "test_vmm_alias_inventory.c"
#define main cache_regression
#include "test_x86_cache.c"
#undef main
#include <limine.h>
#include "../kernel/src/drivers/pro121_fences.h"
#include "../kernel/src/drivers/pro121_tile.h"
#define PRO121_OWNER_TEST
#include "../kernel/src/drivers/pro121_owner.inc"

enum { INSPECTION_LEAVES=3 };
static _Alignas(4096) uint64_t tables[3+INSPECTION_LEAVES][512];
static const uint64_t data=0x92201000,aperture=0xb2200000;
static const uint64_t ring_data=0x90000000ull+16112*4096ull;
static const uint64_t ggtt=0xc0800000;
static bool with_ring,with_table;
static unsigned tag_calls,bad;
static struct pro121_cpu state;
static uint64_t inspect_cr0=1u<<16;
uint64_t vmm_test_guard_cr0(void){return inspect_cr0;}
bool pmm_frame_has_tag(uint64_t p,enum pmm_frame_tag tag) {
    unsigned i=tag_calls%(with_table?6224:with_ring?4176:4160);
    uint64_t expected=i<4160?data+i*4096ull:ring_data+(i-4160)*4096ull;
    if(i>=4176)expected=ggtt+(i-4176)*4096ull;
    assert(tag==PMM_FRAME_RESERVED && p==expected);
    ++tag_calls;
    return tag_calls!=bad;
}
static void reset_cpu(void) {
    assert(!reserved_guard.owner);
    setup();memset(&state,0,sizeof(state));memset(tables,0,sizeof(tables));
    root=kernel_cr3=test_cr3=(uint64_t)tables;
    assert(root<(1ull<<39));
    kernel_pml4=tables[0];test_physical_bits=39;test_maxext=0x80000008;
    test_efer=(1u<<10)|(1u<<11);test_rflags=2;test_nx=(1u<<20)|(1u<<26);
    for(unsigned i=0;i<3;i++)tables[i][0]=(uint64_t)tables[i+1]|3;
    struct limine_memmap_entry entry={.type=LIMINE_MEMMAP_USABLE,.base=root,.length=sizeof(tables)},*ptr=&entry;
    struct limine_memmap_response map={.entries=&ptr,.entry_count=1};
    assert(pro121_ram(&state,&map));
    tag_calls=bad=0;with_ring=with_table=false;
}
static unsigned check_cpu(void){return pro121_cpu_check(&state,root,data,aperture,&io);}
/* Exercise the actual VMM admission gate without installing any CPU mapping. */
static bool admits(enum reserved_mutation kind,uint64_t addr,uint64_t page,uint64_t flags) {
    if(!reserved_mutation_enter(kind,root,addr,page,flags))return false;
    reserved_mutation_leave();
    return true;
}
static void display_guard(bool pinned,bool full) {
    reset_cpu();
    assert(!full || pinned);
    with_ring=pinned;
    with_table=full; /* Hypothetical PMM tags, never inferred from a device BAR. */
    const uint64_t ro=VMM_PAGE_NO_EXECUTE|VMM_PAGE_CACHE_DISABLE;
    const struct vmm_physical_span backing[]={
        {data,4000},{data+4000*4096ull,160},{ring_data,16},{ggtt,2048}
    };
    const struct vmm_physical_span image={aperture,4000},tail={aperture+4000*4096ull,160};
    uint64_t watch[12]={0xc0100000,0xc0070000},ring[16];
    for(unsigned i=0;i<9;i++)watch[2+i]=ggtt+(17+i)*4096ull;
    watch[11]=ggtt+(16111/512)*4096ull;
    for(unsigned i=0;i<16;i++)ring[i]=0xb0000000ull+(16111+i)*4096ull;
    struct vmm_alias_inventory census;
    struct vmm_unmapped_detail why;
    struct vmm_reserved_guard *g=&state.guard;
    /* A single spare aperture plus a separate whole-table window cannot fit. */
    assert(!vmm_reserved_guard_begin_dual_aperture_ports(g,root,backing,2,39,state.ram,state.count,
        (struct vmm_physical_span){aperture,4160},(struct vmm_physical_span){ggtt,2048},
        watch,2,&census,&why));
    assert(why.walk.reason==VMM_ALIAS_INPUT && !reserved_guard.owner);
    assert(vmm_reserved_guard_begin_dual_aperture_ports(g,root,backing,full?4:pinned?3:2,39,
        state.ram,state.count,image,tail,pinned?ring:watch,pinned?16:11,&census,&why));
    if(pinned) {
        /* Simulated leaves only. No baseline until the entire set is held. */
        for(unsigned i=0;i<(full?2u:12u);i++) {
            struct vmm_alias_span leaf={(i+1)*4096ull,watch[i],1};
            tables[3][i+1]=watch[i]|ro|VMM_PAGE_PRESENT|VMM_PAGE_WRITABLE;
            assert(!vmm_reserved_guard_hold_readonly_registers(g,root,&leaf,1));
            tables[3][i+1]&=~(uint64_t)VMM_PAGE_WRITABLE;
            assert(vmm_reserved_guard_hold_readonly_registers(g,root,&leaf,1));
            assert(!admits(RESERVED_PROTECT,leaf.virtual_base,0,ro|VMM_PAGE_WRITABLE));
            assert(!admits(RESERVED_REMOVE,leaf.virtual_base,0,0));
        }
        assert(vmm_reserved_guard_readonly_registers_held(g,root,watch,full?2:12));
    }
    assert(vmm_reserved_guard_check(g,&census,&why));
    for(unsigned i=0;i<4160;i++) {
        assert(!admits(RESERVED_MAP,va,data+i*4096ull,ro|VMM_PAGE_WRITABLE));
        assert(!admits(RESERVED_MAP,va,aperture+i*4096ull,ro|VMM_PAGE_WRITABLE));
    }
    for(unsigned i=0;i<16;i++) {
        assert(admits(RESERVED_MAP,va,ring[i],ro|VMM_PAGE_WRITABLE)==!pinned);
        assert(admits(RESERVED_MAP,va,ring_data+i*4096ull,ro|VMM_PAGE_WRITABLE)==!pinned);
    }
    for(unsigned i=0;i<2;i++)assert(!admits(RESERVED_MAP,va,watch[i],ro|VMM_PAGE_WRITABLE));
    unsigned open=0;
    for(unsigned i=0;i<2048;i++) {
        bool expected=!full && (i<17 || i>25) && !(pinned && i==31);
        uint64_t page=ggtt+i*4096ull;
        assert(admits(RESERVED_MAP,va,page,ro)==expected);
        assert(admits(RESERVED_MAP,va,page,ro|VMM_PAGE_WRITABLE)==expected);
        open+=expected;
    }
    assert(open==(full?0:pinned?2038:2039));
    if(pinned) {
        test_rflags|=512;
        assert(!vmm_reserved_guard_readonly_registers_held(g,root,watch,full?2:12));
        test_rflags&=~512ull;
    }
    assert(vmm_reserved_guard_close(g,&census,&why));
    assert(!reserved_guard.owner && admits(RESERVED_MAP,va,watch[2],ro));
    printf("Pro12,1 %s guard PASS, %u/2048 GGTT pages outside CPU guard\n",
           full?"hypothetical full-table":pinned?"pinned":"temporary",open);
}
#include "test_pro121_vmm_window.inc"
int main(int argc,char **argv) {
    if(argc==2)return inspection_case(argv[1]);
    assert(argc==1);
    assert(!inspection_case("clean"));
    display_guard(false,false);
    display_guard(true,false);
    display_guard(true,true);
    static struct intel_backing_result b={.stolen_base=0x90000000,.stolen_end=0x94000000};
    struct pro121_layout l={.passes=2,.entries=1048576,.reason=6,.aux=4,.enabled=1,
        .windows={{0,8704,10240,0}},.usable=16128,.longest=7423,.run_gpu=8704,.span_gpu=8704,
        .run_data=8705,.span_data=8705,.psr_control=0x100001,.psr_status=0x4000000};
    assert(pro121_cpu_layout(&l,&b));
    l.psr_status|=1;assert(!pro121_cpu_layout(&l,&b));l.psr_status^=1;
    l.span_data--;assert(!pro121_cpu_layout(&l,&b));
    reset_cpu();assert(!check_cpu());
    assert(state.stable && state.entered && state.checked && state.closed && !reserved_guard.owner);
    assert(tag_calls==4*4160 && state.policy[0][0].et==6 && !state.policy[1][3].et);
    reset_cpu();bad=4160;assert(check_cpu()==5 && !state.entered);
    reset_cpu();bad=8320;assert(check_cpu()==7 && state.guard_error==VMM_ALIAS_PMM_RESERVED);
    reset_cpu();tables[3][0]=(data+4159*4096ull)|0x99;
    assert(check_cpu()==6 && state.alias[0]==VMM_ALIAS_PRESENT && state.pat[0]==7);
    reset_cpu();tables[2][0]=aperture|0x1099;
    assert(check_cpu()==6 && state.alias[1]==VMM_ALIAS_PRESENT && state.pat[1]==7);
    reset_cpu();tables[3][1]=0xc0819001ull;
    assert(check_cpu()==7 && state.guard_error==VMM_ALIAS_PRESENT);
    reset_cpu();change_cpu=4;assert(check_cpu()==4 && !state.entered);
    reset_cpu();test_rflags|=512;assert(check_cpu()==1);
    reset_cpu();raw.base[0]=data+4159*4096ull;raw.mask[0]=((1ull<<39)-4096)|0x800;
    assert(check_cpu()==0 && state.policy[0][0].et==255);
    assert(pro121_tile_word(2560,0)==UINT32_MAX && pro121_tile_word(0,1600)==UINT32_MAX);
    for(unsigned i=0;i<4096000;i++) {
        unsigned tile=i/1024;
        assert(pro121_tile_word(tile%20*128+i%128,tile/20*8+i%1024/128)==i);
    }
    puts("Pro12,1 PASS temporary CPU exclusion, two aliases, hidden tail, cache drift, GGTT port, 4096000 X-tile offsets");
}
