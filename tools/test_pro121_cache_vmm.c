/* Real whole-root walker over synthetic page tables. Use host address
 * width for the table pointers and the exact native MMIO page numbers. */
#define SRVROS_VMM_ALIAS_FIXTURE_MAIN alias_fixture
#include "test_vmm_alias_inventory.c"
#include "../kernel/src/drivers/pro121_cache_targets.h"

static bool walk(struct vmm_physical_span q[2],unsigned reason) {
    struct vmm_unmapped_detail d={0};
    bool ok=vmm_diagnostic_kernel_physical_unmapped(root,q,2,52,&ram[1],1,&result,&d);
    assert(d.walk.reason==reason);
    return ok;
}

int main(void) {
    for(unsigned i=0;i<260;i++){t[i]=aligned_alloc(4096,4096);assert(t[i]);}
    layout();
    for(unsigned i=3;i<9;i++)memset(t[i],0,4096);
    struct vmm_physical_span q[2]={{0xc0880000,9},{0xc0888000,9}};
    assert(!walk(q,VMM_ALIAS_INPUT)); /* Reproduce native 803ebe43c2bde604. */
    const uint64_t starts[][2]={{0xc0900000,0xc0910000},{0xc0880000,0xc0889000},{0xc0004000,0xc0101000}};
    const unsigned lengths[][2]={{9,9},{9,8},{1,1}};
    unsigned total=0;
    for(unsigned group=0;group<3;group++) {
        assert(cache_targets(group,q) && walk(q,0));
        for(unsigned i=0;i<2;i++) {
            assert(q[i].physical==starts[group][i] && q[i].pages==lengths[group][i]);
            for(unsigned j=0;j<q[i].pages;j++) {
                uint64_t addr=q[i].physical+4096ull*j;
                t[8][511]=addr|3;
                assert(!walk(q,VMM_ALIAS_PRESENT) && t[8][511]==(addr|3));
                t[8][511]=0;
                ++total;
            }
        }
        assert(walk(q,0));
    }
    assert(total==37 && !cache_targets(3,q));
    struct vmm_alias_span span={va,0xc0004000,1};
    uint64_t entry=span.physical|VMM_PAGE_PRESENT|VMM_PAGE_NO_EXECUTE|
        VMM_PAGE_CACHE_DISABLE|VMM_PAGE_WRITE_THROUGH;
    t[3][0]=entry;
    assert(vmm_diagnostic_unique_reserved_alias(root,&span,52,&ram[1],1));
    assert(vmm_kernel_mmio_pat3_matches(root,va,span.physical,52,false));
    t[8][511]=entry;
    assert(!vmm_diagnostic_unique_reserved_alias(root,&span,52,&ram[1],1));
    t[8][511]=0;
    const uint64_t changes[]={VMM_PAGE_WRITABLE,VMM_PAGE_USER,VMM_PAGE_NO_EXECUTE,
        VMM_PAGE_CACHE_DISABLE,VMM_PAGE_WRITE_THROUGH,128,VMM_PAGE_PRESENT};
    for(unsigned i=0;i<sizeof(changes)/sizeof(changes[0]);i++) {
        t[3][0]=entry^changes[i];
        assert(!vmm_kernel_mmio_pat3_matches(root,va,span.physical,52,false));
    }
    t[3][0]=0;
    assert(cache_targets(2,q) && walk(q,0));
    for(unsigned i=0;i<260;i++)free(t[i]);
    puts("PASS prior overlap refused, 3 disjoint queries, 37 individual alias conflicts refused");
    return 0;
}
