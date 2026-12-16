/* Linux non-PIE fixture keeps the actual test tables below the 39-bit limit. */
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

static _Alignas(4096) uint64_t tables[4][512];
static const uint64_t data=0x92201000,aperture=0xb2200000;
static unsigned tag_calls,bad;
static struct pro121_cpu state;
uint64_t vmm_test_guard_cr0(void){return 1u<<16;}
bool pmm_frame_has_tag(uint64_t p,enum pmm_frame_tag tag) {
    assert(tag==PMM_FRAME_RESERVED && p==data+(tag_calls%4160)*4096ull);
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
    tag_calls=bad=0;
}
static unsigned check_cpu(void){return pro121_cpu_check(&state,root,data,aperture,&io);}
int main(void) {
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
