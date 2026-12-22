/* Actual-source tests of preparation and checked user-root creation. */
#define _GNU_SOURCE
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
static uint64_t test_cr3,test_flags,test_efer=(1ull<<11);
static uint32_t test_max=0x80000001u,test_features=(1u<<20)|(1u<<26);
static unsigned switches,allocs,frees,msrs,root_reads,flag_reads,ram_lookups;
static bool create_mode,create_alloc_failure;
static uint64_t create_frame,*create_output,create_expected_output,create_initial_flags;
static unsigned irq_saves,irq_restores;
static uint64_t vmm_test_irq_save(void) {
    assert(create_mode && create_output && !*create_output);
    const uint64_t *page=(const uint64_t *)(uintptr_t)create_frame;
    for(unsigned i=0;i<512;i++)assert(!page[i]); /* Zeroed before exclusion. */
    uint64_t saved=test_flags;test_flags&=~(1ull<<9);irq_saves++;return saved;
}
static void vmm_test_irq_restore(uint64_t flags) {
    assert(create_mode && !(test_flags&(1ull<<9)) && flags==create_initial_flags);
    assert(create_output && *create_output==create_expected_output);
    test_flags=flags;irq_restores++;
}
static uint64_t vmm_test_cr3(void) { root_reads++;return test_cr3; }
static void vmm_test_write_cr3(uint64_t v) { test_cr3=v;switches++; }
static uint64_t vmm_test_rflags(void) { flag_reads++;return test_flags; }
static void vmm_test_cpuid(uint32_t leaf,uint32_t *a,uint32_t *b,uint32_t *c,uint32_t *d) {
    *a=*b=*c=*d=0;if(leaf==0x80000000u)*a=test_max;if(leaf==0x80000001u)*d=test_features;
}
static uint64_t vmm_test_efer(void) { msrs++;return test_efer; }
#define SRVROS_VMM_HOST_TEST
#ifndef SRVROS_VMM_ROOT_OBSERVER_FILE
#define SRVROS_VMM_ROOT_OBSERVER_FILE "../kernel/src/memory/vmm.c"
#endif
#include SRVROS_VMM_ROOT_OBSERVER_FILE
uint64_t pmm_alloc_frames_above_tagged(uint64_t n,uint64_t m,enum pmm_frame_tag tag) {
    assert(create_mode && n==1 && m==VMM_PAGE_TABLE_MIN_PHYSICAL && tag==PMM_FRAME_PAGE_TABLE);
    assert(test_flags==create_initial_flags && create_output && !*create_output);
    allocs++;return create_alloc_failure ? 0 : create_frame;
}
void pmm_free_frame(uint64_t p) {
    assert(create_mode && p==create_frame && !find_address_space_record(p));frees++;
}
void *pmm_phys_to_virt(uint64_t p) { ram_lookups++;return (void *)(uintptr_t)p; }
void console_printf(const char *fmt,...) { (void)fmt;assert(!"unexpected console"); }
static uint64_t *tables[5]; /* kernel root, PDPT, PD, PT, staged root */
static size_t host_page;
static const uint64_t va=UINT64_C(0xffff800000001000);
static uint64_t root(void) { return (uint64_t)tables[4]; }
static void check(uint64_t target,bool expected)
{
    uint64_t saved[5][512], saved_cr3=test_cr3, saved_kernel=kernel_cr3;
    uint64_t *saved_kernel_pml4=kernel_pml4;
    struct kernel_mapping maps[VMM_MAX_KERNEL_MAPPINGS];
    struct address_space_record records[VMM_MAX_ADDRESS_SPACES];
    uint64_t spaces[VMM_MAX_ADDRESS_SPACES];
    for(unsigned i=0;i<5;i++)memcpy(saved[i],tables[i],4096);
    memcpy(maps,kernel_mappings,sizeof(maps));memcpy(records,address_space_records,sizeof(records));
    memcpy(spaces,address_spaces,sizeof(spaces));
    uint64_t registry_occupancy=address_space_occupancy;
    uint64_t count=kernel_mapping_count,space_count=address_space_count,flags=test_flags,efer=test_efer;
    uint32_t max=test_max,features=test_features;unsigned sw=switches,al=allocs,fr=frees;
    assert(vmm_prepare_user_kernel_mappings(target)==expected);
    for(unsigned i=0;i<4;i++)assert(!memcmp(saved[i],tables[i],4096));
    for(unsigned i=0;i<5;i++)for(size_t j=4096;j<host_page;j++)
        assert(((const unsigned char *)tables[i])[j]==0xa5);
    assert(!memcmp(saved[4],tables[4],2048));
    if(expected)assert(!memcmp(tables[4]+256,tables[0]+256,2048));
    else assert(!memcmp(saved[4]+256,tables[4]+256,2048));
    assert(address_space_occupancy==registry_occupancy);
    assert(!memcmp(maps,kernel_mappings,sizeof(maps)) && !memcmp(records,address_space_records,sizeof(records)));
    assert(!memcmp(spaces,address_spaces,sizeof(spaces)) && kernel_mapping_count==count && address_space_count==space_count);
    assert(test_cr3==saved_cr3 && kernel_cr3==saved_kernel && test_flags==flags && test_efer==efer);
    assert(kernel_pml4==saved_kernel_pml4);
    assert(test_max==max && test_features==features && switches==sw && allocs==al && frees==fr);
}
static void reset_mapping(void)
{
    for(unsigned i=0;i<5;i++)memset(tables[i],0,4096);
    const uint64_t rw=VMM_PAGE_PRESENT|VMM_PAGE_WRITABLE;
    tables[0][256]=(uint64_t)tables[1]|rw;tables[1][0]=(uint64_t)tables[2]|rw;
    tables[2][0]=(uint64_t)tables[3]|rw;tables[3][1]=0x2000|rw;
    /* Unrecorded upper entries still copy as part of the inherited kernel half. */
    tables[0][400]=0xabc000|rw;tables[4][400]=0xdef000|rw;
    tables[4][0]=0x551000|rw;
    kernel_mapping_count=1;kernel_mappings[0]=(struct kernel_mapping){va,0x2000,VMM_PAGE_WRITABLE};
    kernel_cr3=(uint64_t)tables[0];kernel_pml4=tables[0];test_cr3=kernel_cr3;test_flags=0x46;
    test_max=0x80000001u;test_features=(1u<<20)|(1u<<26);test_efer=1ull<<11;
    address_space_occupancy=0;memset(address_space_records,0,sizeof(address_space_records));memset(address_spaces,0,sizeof(address_spaces));
    address_space_set_occupied(0,true);address_space_records[0]=(struct address_space_record){.root=root(),.tables={0x123000},.table_count=1};
    address_spaces[0]=root();address_space_count=1;
}
static bool user_owned;
bool pmm_frame_has_tag(uint64_t frame,enum pmm_frame_tag tag) {
    assert(frame==0x2000 && tag==PMM_FRAME_USER);
    return user_owned;
}
static void removal_tests(void) {
    reset_mapping();
    tables[0][256]=0;
    tables[4][0]=(uint64_t)tables[1]|VMM_PAGE_PRESENT|VMM_PAGE_USER;
    uint64_t old=tables[3][1];
    test_flags=0x246;
    assert(vmm_try_unmap_user_page(root(),4096,0x2000)==VMM_RETIRE_BUSY);
    test_flags=0x46;
    assert(vmm_try_unmap_user_page(root(),4096,0x2000)==VMM_RETIRE_MISMATCH);
    user_owned=true;
    assert(vmm_try_unmap_user_page(root(),4096,0x3000)==VMM_RETIRE_MISMATCH);
    assert(vmm_try_unmap_user_page(root(),4097,0x2000)==VMM_RETIRE_MISMATCH);
    assert(vmm_try_unmap_user_page(kernel_cr3,4096,0x2000)==VMM_RETIRE_MISMATCH);
    tables[2][0]|=PAGE_LARGE;
    assert(vmm_try_unmap_user_page(root(),4096,0x2000)==VMM_RETIRE_MISMATCH);
    tables[2][0]&=~PAGE_LARGE;
    assert(tables[3][1]==old && !reserved_mutations);
    assert(vmm_try_unmap_user_page(root(),4096,0x2000)==VMM_RETIRED);
    assert(!tables[3][1] && vmm_try_unmap_user_page(root(),4096,0x2000)==VMM_RETIRE_MISMATCH);
    assert(!reserved_mutations && test_cr3==kernel_cr3 && test_flags==0x46);
}
static void generation_tests(void) {
    reset_mapping();unregister_address_space(root());
    create_mode=true;create_frame=root();
    unsigned before=frees;
    assert(register_address_space(root()));
    uint64_t first=vmm_root_generation(root());
    assert(first && vmm_root_pin(root(),first) && vmm_root_pin(root(),first));
    assert(vmm_switch_pinned(root(),first) && test_cr3==root());
    assert(vmm_root_drain(root(),first)==VMM_RETIRE_BUSY && !vmm_root_pin(root(),first));
    assert(vmm_switch_pinned(kernel_cr3,0) && vmm_root_unpin(root(),first));
    assert(vmm_finish_drain(root(),first)==VMM_RETIRE_BUSY && frees==before);
    assert(vmm_switch_pinned(root(),first) && vmm_switch_pinned(kernel_cr3,0));
    assert(vmm_root_unpin(root(),first) && !vmm_root_unpin(root(),first));
    assert(vmm_root_drain(root(),first)==VMM_RETIRED);
    assert(vmm_try_destroy_address_space(root())==VMM_RETIRE_BUSY);
    assert(vmm_finish_drain(root(),first)==VMM_RETIRED && frees==before+1);
    assert(register_address_space(root()));
    uint64_t second=vmm_root_generation(root());
    assert(second>first && vmm_root_pin(root(),second));
    assert(!vmm_root_pin(root(),first) && !vmm_root_unpin(root(),first));
    assert(!vmm_switch_pinned(root(),first) && test_cr3==kernel_cr3);
    assert(vmm_root_drain(root(),first)==VMM_RETIRE_MISMATCH);
    assert(vmm_finish_drain(root(),first)==VMM_RETIRE_MISMATCH && frees==before+1);
    assert(vmm_root_pinned(root(),second));
    test_flags|=512;
    assert(!vmm_root_pin(root(),second) && !vmm_switch_pinned(root(),second));
    test_flags&=~512ull;
    assert(vmm_root_unpin(root(),second));
    assert(vmm_root_drain(root(),second)==VMM_RETIRED);
    assert(vmm_finish_drain(root(),second)==VMM_RETIRED && frees==before+2);
    uint64_t last=last_root_generation;
    last_root_generation=UINT64_MAX;
    assert(!register_address_space(root()) && !address_space_count && !address_space_occupancy);
    last_root_generation=last;create_mode=false;
    puts("root-lifetime: PASS drain, multiple pins, same-frame reuse, stale references and overflow");
}

static void create_tests(void)
{
    uint64_t kernel_snapshot[4][512];
    for(unsigned initial_if=0;initial_if<2;initial_if++) {
        reset_mapping();memset(address_spaces,0,sizeof(address_spaces));
        address_space_occupancy=0;memset(address_space_records,0,sizeof(address_space_records));address_space_count=0;
        uint64_t out=UINT64_MAX;
        create_mode=true;create_frame=root();create_output=&out;create_alloc_failure=false;
        create_initial_flags=initial_if?0x246:0x46;test_flags=create_initial_flags;
        create_expected_output=create_frame;
        for(unsigned i=0;i<4;i++)memcpy(kernel_snapshot[i],tables[i],4096);
        unsigned a=allocs,f=frees,s=irq_saves,r=irq_restores,sw=switches;
        uint64_t gen=0;
        if (!initial_if) {
            assert(vmm_create_process_space(&out,&gen) && out==create_frame);
            assert(gen && vmm_root_generation(out)==gen);
            assert(vmm_try_destroy_address_space(out)==VMM_RETIRE_BUSY);
        } else assert(vmm_create_address_space(&out) && out==create_frame);
        assert(allocs==a+1 && frees==f && irq_saves==s+1 && irq_restores==r+1);
        assert(test_flags==create_initial_flags && switches==sw && test_cr3==kernel_cr3);
        assert(address_space_count==1 && address_spaces[0]==create_frame && find_address_space_record(create_frame));
        for(unsigned i=0;i<256;i++)assert(!tables[4][i]);
        assert(!memcmp(tables[4]+256,tables[0]+256,2048));
        for(unsigned i=0;i<4;i++)assert(!memcmp(kernel_snapshot[i],tables[i],4096));
        create_mode=false;
    }
    reset_mapping();memset(address_spaces,0,sizeof(address_spaces));
    address_space_occupancy=0;memset(address_space_records,0,sizeof(address_space_records));address_space_count=0;
    uint64_t out=UINT64_MAX;create_mode=true;create_frame=root();create_output=&out;
    create_initial_flags=test_flags=0x246;create_expected_output=0;create_alloc_failure=true;
    unsigned a=allocs,f=frees,s=irq_saves,r=irq_restores;
    assert(!vmm_create_address_space(&out) && !out);
    assert(allocs==a+1 && frees==f && irq_saves==s && irq_restores==r && test_flags==0x246);
    create_alloc_failure=false;
    /* The first registry record is valid; a later stale record must roll
     * back registration and free exactly the newly allocated root. */
    kernel_mapping_count=2;kernel_mappings[1]=(struct kernel_mapping){va+4096,0x3000,VMM_PAGE_WRITABLE};
    for(unsigned i=0;i<4;i++)memcpy(kernel_snapshot[i],tables[i],4096);
    out=UINT64_MAX;a=allocs;f=frees;s=irq_saves;r=irq_restores;
    assert(!vmm_create_address_space(&out) && !out);
    assert(allocs==a+1 && frees==f+1 && irq_saves==s+1 && irq_restores==r+1);
    assert(!address_space_count && !find_address_space_record(create_frame) && test_flags==0x246);
    for(unsigned i=0;i<512;i++)assert(!tables[4][i]);
    for(unsigned i=0;i<4;i++)assert(!memcmp(kernel_snapshot[i],tables[i],4096));
    reset_mapping();kernel_mapping_count=1;address_space_count=VMM_MAX_ADDRESS_SPACES;
    for(unsigned i=0;i<VMM_MAX_ADDRESS_SPACES;i++) {
        address_spaces[i]=0x100000+(uint64_t)i*4096;
        address_space_set_occupied(i,true);address_space_records[i]=(struct address_space_record){.root=address_spaces[i]};
    }
    uint64_t spaces[VMM_MAX_ADDRESS_SPACES];struct address_space_record records[VMM_MAX_ADDRESS_SPACES];
    memcpy(spaces,address_spaces,sizeof(spaces));memcpy(records,address_space_records,sizeof(records));
    out=UINT64_MAX;create_output=&out;create_initial_flags=test_flags=0x46;
    a=allocs;f=frees;s=irq_saves;r=irq_restores;
    assert(!vmm_create_address_space(&out) && !out);
    assert(allocs==a+1 && frees==f+1 && irq_saves==s+1 && irq_restores==r+1);
    assert(test_flags==0x46 && !memcmp(spaces,address_spaces,sizeof(spaces)) && !memcmp(records,address_space_records,sizeof(records)));
    kernel_pml4=NULL;out=UINT64_MAX;a=allocs;
    assert(!vmm_create_address_space(&out) && !out && allocs==a);
    assert(!vmm_create_address_space(NULL) && allocs==a);
    create_mode=false;create_output=NULL;
}
/* The actual original guard is evaluated once, without a translation walk or
 * context mutation. Faults short-circuit in the same order as boolean callers. */
static void root_observation_case(uint64_t expected,unsigned reason,uint64_t detail,unsigned cr3_reads,unsigned lookups) {
    struct vmm_range_observation d;memset(&d,0xa5,sizeof(d));
    unsigned rr=root_reads,fr=flag_reads,ram=ram_lookups,sw=switches;
    uint64_t cr3=test_cr3,flags=test_flags,count=address_space_count,occupancy=address_space_occupancy;
    assert(vmm_diagnostic_sole_kernel_root_observe(expected,&d)==(reason==0));
    assert(d.phase==(reason?1u:4u) && d.reason==reason && !d.level && !d.checked && d.detail==detail);
    assert(root_reads==rr+cr3_reads && flag_reads==fr+1 && ram_lookups==ram+lookups);
    assert(test_cr3==cr3 && test_flags==flags && switches==sw);
    assert(address_space_count==count && address_space_occupancy==occupancy);
}
static void root_observation_tests(void) {
    reset_mapping();address_space_count=address_space_occupancy=0;test_flags=2;
    root_observation_case(kernel_cr3,0,0,1,1);
    assert(vmm_diagnostic_sole_kernel_root_observe(kernel_cr3,NULL));
    test_flags|=512;address_space_count=3;test_cr3|=24;
    root_observation_case(0,VMM_RANGE_IRQ,512,0,0);test_flags=2;
    root_observation_case(0,VMM_RANGE_ROOT,0,0,0);
    root_observation_case(kernel_cr3|1,VMM_RANGE_ROOT,0,0,0);
    root_observation_case(kernel_cr3+4096,VMM_RANGE_KERNEL,0,0,0);
    /* Preserve every low bit, including PWT/PCD, in the original failure.
     * Same-base tagged contexts remain refused; no CR3 normalization/store. */
    for(unsigned low=1;low<4096;low++){
        test_cr3=kernel_cr3|low;
        root_observation_case(kernel_cr3,VMM_RANGE_CURRENT,low,1,0);
    }
    test_cr3=kernel_cr3+4096;root_observation_case(kernel_cr3,VMM_RANGE_CURRENT,0,1,0);
    test_cr3=kernel_cr3;kernel_pml4=NULL;
    root_observation_case(kernel_cr3,VMM_RANGE_PML4,0,1,0);
    kernel_pml4=tables[1];root_observation_case(kernel_cr3,VMM_RANGE_POINTER,0,1,1);
    kernel_pml4=tables[0];root_observation_case(kernel_cr3,VMM_RANGE_COUNT,3,1,1);
    address_space_count=0;
    for(unsigned bit=0;bit<64;bit++){
        address_space_occupancy=1ull<<bit;
        root_observation_case(kernel_cr3,VMM_RANGE_OCCUPANCY,1ull<<bit,1,1);
    }
    address_space_occupancy=0;root_observation_case(kernel_cr3,0,0,1,1);
}
int main(void)
{
    long page=sysconf(_SC_PAGESIZE);assert(page>=4096 && page%4096==0);host_page=(size_t)page;
    for(unsigned i=0;i<5;i++) {
        tables[i]=mmap(NULL,host_page,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANON,-1,0);
        assert(tables[i]!=MAP_FAILED);memset(tables[i],0xa5,host_page);
    }
    root_observation_tests();
    reset_mapping();
    address_space_count=0;address_space_occupancy=0;memset(address_space_records,0,sizeof(address_space_records));
    test_cr3=kernel_cr3;test_flags=2;
    assert(vmm_diagnostic_sole_kernel_root(kernel_cr3));
    assert(!vmm_diagnostic_sole_kernel_root(0));
    assert(!vmm_diagnostic_sole_kernel_root(kernel_cr3|1));
    test_flags|=1ull<<9;assert(!vmm_diagnostic_sole_kernel_root(kernel_cr3));test_flags=2;
    test_cr3|=1;assert(!vmm_diagnostic_sole_kernel_root(kernel_cr3));test_cr3=kernel_cr3;
    address_space_count=1;assert(!vmm_diagnostic_sole_kernel_root(kernel_cr3));address_space_count=0;
    for(unsigned bit=0;bit<64;bit++){
        address_space_set_occupied(bit,true);assert(!vmm_diagnostic_sole_kernel_root(kernel_cr3));
        address_space_set_occupied(bit,false);assert(vmm_diagnostic_sole_kernel_root(kernel_cr3));
    }
    address_space_occupancy=UINT64_MAX;assert(!vmm_diagnostic_sole_kernel_root(kernel_cr3));address_space_occupancy=0;
    for(unsigned i=0;i<64;i++)assert(register_address_space(0x4000000+i*4096));
    assert(address_space_count==64 && address_space_occupancy==UINT64_MAX);
    assert(!register_address_space(0x5000000));
    for(unsigned i=0;i<64;i++){
        unsigned slot=(i*17)&63;uint64_t bit=1ull<<slot;
        assert(find_address_space_record(0x4000000+slot*4096));
        uint64_t before=address_space_occupancy;unregister_address_space(0x4000000+slot*4096);
        assert(address_space_occupancy==(before&~bit) && !find_address_space_record(0x4000000+slot*4096));
    }
    assert(!address_space_count && !address_space_occupancy && vmm_diagnostic_sole_kernel_root(kernel_cr3));
    reset_mapping();check(root(),true); /* Inactive differing target copies. */
    generation_tests();removal_tests();create_tests();reset_mapping();check(root(),true);
    test_cr3=root()|5;
    /* The active identical root is mapped read-only: even idempotent stores
     * must fault, establishing that success performs no target writes. */
    assert(mprotect(tables[4],host_page,PROT_READ)==0);
    check(root(),true);
    assert(mprotect(tables[4],host_page,PROT_READ|PROT_WRITE)==0);
    tables[4][400]^=0x1000;check(root(),false);tables[4][400]^=0x1000;
    kernel_mapping_count=2;kernel_mappings[1]=(struct kernel_mapping){va+4096,0x3000,VMM_PAGE_WRITABLE};
    assert(mprotect(tables[4],host_page,PROT_READ)==0);
    check(root(),false); /* Matching active root still validates every record. */
    assert(mprotect(tables[4],host_page,PROT_READ|PROT_WRITE)==0);
    test_cr3=kernel_cr3;kernel_mapping_count=1;
    /* Empty and plain mappings do not require NX or 1 GiB capability. */
    test_max=0;test_features=0;test_efer=0;unsigned old_msrs=msrs;
    kernel_mapping_count=0;check(root(),true);kernel_mapping_count=1;check(root(),true);assert(msrs==old_msrs);
    reset_mapping();kernel_mappings[0].flags|=VMM_PAGE_PRESENT;check(root(),true);
    uint64_t *anc[]={&tables[0][256],&tables[1][0],&tables[2][0]};
    for(unsigned i=0;i<3;i++) {
        *anc[i]&=~VMM_PAGE_PRESENT;check(root(),false);*anc[i]|=VMM_PAGE_PRESENT;
        *anc[i]&=~VMM_PAGE_WRITABLE;check(root(),false);*anc[i]|=VMM_PAGE_WRITABLE;
        *anc[i]|=VMM_PAGE_NO_EXECUTE;check(root(),false);*anc[i]&=~VMM_PAGE_NO_EXECUTE;
        /* Ancestor cache attributes do not alter leaf cache attributes. */
        *anc[i]|=VMM_PAGE_WRITE_THROUGH|VMM_PAGE_CACHE_DISABLE;check(root(),true);
        *anc[i]&=~(VMM_PAGE_WRITE_THROUGH|VMM_PAGE_CACHE_DISABLE);
    }
    tables[3][1]|=VMM_PAGE_USER;
    check(root(),true); /* Ancestor supervisor permission masks a user leaf. */
    for(unsigned i=0;i<3;i++)*anc[i]|=VMM_PAGE_USER;
    check(root(),false);
    for(unsigned i=0;i<3;i++)*anc[i]&=~VMM_PAGE_USER;
    tables[3][1]&=~VMM_PAGE_USER;check(root(),true);
    tables[2][0]&=~VMM_PAGE_WRITABLE;kernel_mappings[0].flags&=~VMM_PAGE_WRITABLE;
    check(root(),true); /* Read-only ancestor masks writable leaf. */
    tables[2][0]|=VMM_PAGE_WRITABLE;check(root(),false);
    kernel_mappings[0].flags|=VMM_PAGE_WRITABLE;
    tables[0][256]|=VMM_PAGE_NO_EXECUTE;kernel_mappings[0].flags|=VMM_PAGE_NO_EXECUTE;
    check(root(),true); /* Effective ancestor NX with executable leaf. */
    tables[0][256]&=~VMM_PAGE_NO_EXECUTE;kernel_mappings[0].flags&=~VMM_PAGE_NO_EXECUTE;
    tables[3][1]|=VMM_PAGE_NO_EXECUTE;check(root(),false);
    kernel_mappings[0].flags|=VMM_PAGE_NO_EXECUTE;check(root(),true);
    test_features=1u<<26;check(root(),false);test_features=(1u<<20)|(1u<<26);
    test_efer=(1u<<8)|(1u<<10);check(root(),false);test_efer=1u<<11;
    tables[3][1]&=~VMM_PAGE_NO_EXECUTE;kernel_mappings[0].flags&=~VMM_PAGE_NO_EXECUTE;
    tables[3][1]|=VMM_PAGE_WRITE_THROUGH|VMM_PAGE_CACHE_DISABLE;check(root(),false);
    kernel_mappings[0].flags|=VMM_PAGE_WRITE_THROUGH;check(root(),false);
    kernel_mappings[0].flags&=~VMM_PAGE_WRITE_THROUGH;
    kernel_mappings[0].flags|=VMM_PAGE_CACHE_DISABLE;check(root(),false);
    kernel_mappings[0].flags&=~VMM_PAGE_CACHE_DISABLE;
    kernel_mappings[0].flags|=VMM_PAGE_WRITE_THROUGH|VMM_PAGE_CACHE_DISABLE;check(root(),true);
    tables[3][1]|=1ull<<7;check(root(),false);tables[3][1]&=~(1ull<<7);
    tables[3][1]|=(1ull<<5)|(1ull<<6);check(root(),true);
    reset_mapping();tables[2][0]=0x200000|VMM_PAGE_PRESENT|VMM_PAGE_WRITABLE|PAGE_LARGE;
    kernel_mappings[0].physical_address=0x201000;check(root(),true);
    tables[2][0]|=1ull<<12;check(root(),false);tables[2][0]&=~(1ull<<12);
    kernel_mappings[0].physical_address=0x200000;check(root(),false);
    reset_mapping();tables[1][0]=0x40000000|VMM_PAGE_PRESENT|VMM_PAGE_WRITABLE|PAGE_LARGE;
    kernel_mappings[0].physical_address=0x40001000;check(root(),true);
    test_features=1u<<20;check(root(),false);test_features=1u<<26;test_efer=0;check(root(),true);
    tables[1][0]|=1ull<<12;check(root(),false);
    reset_mapping();kernel_mapping_count=2;kernel_mappings[1]=(struct kernel_mapping){va+4096,0x3000,VMM_PAGE_WRITABLE};
    check(root(),false); /* First valid record must not publish any target bytes. */
    kernel_mappings[1]=(struct kernel_mapping){va,0x3000,VMM_PAGE_WRITABLE};check(root(),false);
    reset_mapping();kernel_mappings[0].virtual_address=0x1000;check(root(),false);
    kernel_mappings[0].virtual_address=va+1;check(root(),false);
    kernel_mappings[0].virtual_address=va;kernel_mappings[0].physical_address=0x2001;check(root(),false);
    kernel_mappings[0].physical_address=0x2000;kernel_mappings[0].flags|=VMM_PAGE_USER;check(root(),false);
    kernel_mappings[0].flags=VMM_PAGE_WRITABLE|(1ull<<9);check(root(),false);
    reset_mapping();kernel_mapping_count=VMM_MAX_KERNEL_MAPPINGS+1;check(root(),false);
    reset_mapping();test_flags=0x246;check(root(),false);test_flags=0x46;
    check(0,false);check(root()|1,false);check(root()|(1ull<<63),false);check(kernel_cr3,false);
    address_space_set_occupied(0,false);check(root(),false);address_space_set_occupied(0,true);
    kernel_pml4=NULL;check(root(),false);kernel_pml4=tables[0];
    kernel_pml4=tables[1];check(root(),false);kernel_pml4=tables[0];
    kernel_cr3|=1;check(root(),false);kernel_cr3&=~1ull;
    kernel_cr3=0;check(root(),false);
    for(unsigned i=0;i<5;i++)assert(munmap(tables[i],host_page)==0);
    puts("vmm-prepare-host: PASS (mapping validation and checked root creation)");
}
