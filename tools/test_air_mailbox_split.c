#include <stdint.h>
#define SRVROS_AIR_SPLIT
#define SRVROS_VMM_ALIAS_FIXTURE_MAIN split_inventory_regression
static void vmm_test_split_invalidate(uint64_t);
#include "test_vmm_alias_inventory.c"

static unsigned faults, calls, flushes;
static struct air_split_report report;
uint64_t pmm_hhdm_offset(void) { return 0xffff800000000000ull; }
bool pmm_frame_has_tag(uint64_t address,enum pmm_frame_tag tag)
{
    if (address==(uint64_t)t[9]) return tag==PMM_FRAME_DMA && faults!=1;
    return tag==PMM_FRAME_RESERVED && address>=AIR_OPREGION_START && address<AIR_OPREGION_START+12288;
}
static void vmm_test_split_invalidate(uint64_t address)
{
    unsigned i=flushes++;
    unsigned index=i<512 ? i : i<518 ? AIR_FIRST+(i-512)%3 : i-518;
    assert(index<512 && address==AIR_LARGE_VA+4096*index);
}
static bool exercise(void *ctx)
{
    ++calls;
    assert(ctx==&report && split_busy && flushes==515);
    assert(!reserved_mutation_enter(RESERVED_ROOT,0,0,0,0));
    assert(!reserved_mutation_enter(RESERVED_MAP,root,AIR_LARGE_VA,pa,0));
    for(unsigned i=0;i<512;i++) {
        uint64_t e=t[9][i];
        if(i>=259 && i<262) assert(!e);
        else assert(e==((0x8ac00000ull+4096*i)|0x23));
    }
    if(faults==5)t[9][17]|=64;
    if(faults==6)t[9][258]^=4096;
    if(faults==7)t[9][259]=0x8ad03003;
    if(faults==8)test_cr3^=4096;
    if(faults==9)test_rflags|=512;
    if(faults==10)t[2][pd_index(AIR_LARGE_VA)]^=4096;
    return faults!=4;
}
static void prepare(void)
{
    layout();
    report=(struct air_split_report){0};
    split_busy=false;calls=flushes=0;
    uint64_t frame=(uint64_t)t[9];
    t[0][pml4_index(frame)]=(uint64_t)t[10]|3;
    t[10][pdpt_index(frame)]=(uint64_t)t[11]|3;
    t[11][pd_index(frame)]=(uint64_t)t[12]|3;
    t[12][pt_index(frame)]=frame|3;
    uint64_t pd=(uint64_t)t[2];
    assert(pdpt_index(pd)==pdpt_index(frame) && pml4_index(pd)==pml4_index(frame));
    unsigned leaf=pd_index(pd)==pd_index(frame)?12:13;
    t[11][pd_index(pd)]=(uint64_t)t[leaf]|3;
    t[leaf][pt_index(pd)]=pd|(faults==14?1:3);
    t[1][0]=0;t[1][pdpt_index(AIR_LARGE_VA)]=(uint64_t)t[2]|3;
    memset(t[2],0,4096);
    t[2][pd_index(AIR_LARGE_VA)]=AIR_LEAF;
    if(faults==2)t[2][pd_index(AIR_LARGE_VA)]|=4096;
    if(faults==3)t[2][0]=AIR_LEAF;
    if(faults==11)t[2][pd_index(AIR_LARGE_VA)]|=0x40;
    if(faults==12)t[0][256]&=~2ull;
    if(faults==13)test_rflags|=512;
}
int main(void)
{
    for(unsigned i=0;i<260;i++){t[i]=aligned_alloc(4096,4096);assert(t[i]);}
    for(faults=0;faults<=14;faults++) {
        prepare();
        bool ok=air_mailbox_split(&report,root,(uint64_t)t[9],&ram[1],1,false,exercise,&report);
        assert(ok==(faults==0 || faults==5));
        if(!faults || faults==4 || faults==5) {
            assert(calls==1 && !report.retained && !split_busy && report.returned==512 && flushes==1030);
            assert(t[2][pd_index(AIR_LARGE_VA)]==(AIR_LEAF|(faults==5 ? 64 : 0)));
        } else if(faults>=6 && faults<=10) assert(report.retained && split_busy && calls==1);
        else assert(!calls && !flushes && !report.retained && !split_busy);
    }
    for(unsigned i=0;i<260;i++)free(t[i]);
    puts("PASS 509 neighbors, 3 holes, 1030 invalidations, dirty propagation, refusal and retained faults");
}
