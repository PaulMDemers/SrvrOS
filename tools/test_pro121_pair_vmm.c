/* CPU0-only host rehearsal. Run SrvrOS VMM against synthetic 39-bit frames.
 * No pointer to device memory, no privileged instructions, no PMM releases. */
#if !__STDC_HOSTED__
#error Pro pair isolation requires host memory
#endif
#include <stdint.h>
static void *table_pointer(uint64_t);
#define SRVROS_VMM_TEST_PHYS_TO_VIRT table_pointer
#define SRVROS_VMM_TEST_INSPECTION
#define SRVROS_VMM_ALIAS_INVENTORY_TEST
#define main user_range_regression
#include "test_vmm_user_range.c"
#undef main
#define SRVROS_PRO121_DESKTOP_MODEL
#include "pro121_high_ram.h"
#include "../kernel/src/drivers/pro121_cache_targets.h"

#define DIRECT 0xffff800000000000ull
#define ROOT 0x10000000ull
#define SCRATCH (DIRECT+0x3000)
#define ORDINARY 0x20000000ull
#define SPARE (0x8c000000ull+8705ull*4096)
#define GGTT 0xc0800000ull
#define GIB (1ull<<30)
#define MIB2 (1ull<<21)
enum { RUNS=6, TABLES=4+4*RUNS, TOTAL=8320 };
static _Alignas(4096) uint64_t tables[TABLES][512];
static const struct vmm_alias_ram ram[]={{ROOT,sizeof tables},{1ull<<32,(1ull<<39)-(1ull<<32)}};
static const struct vmm_physical_span spare[]={{SPARE,4000},{SPARE+4000*4096,160}};
static const uint64_t ports[]={0xc0004000,0xc0101000,0xc0100000,0xc0070000};
static struct vmm_alias_inventory census;
static struct vmm_unmapped_detail why;
static struct vmm_reserved_guard guard;
static unsigned fault;
static uint64_t base(unsigned i) {return pro121_high_pa[i/3][i%3];}
static unsigned length(unsigned i) {return i%3==2?1360:1400;}
static uint64_t frame(unsigned t) {assert(t<TABLES);return ROOT+t*4096ull;}
static void *table_pointer(uint64_t p) {
    assert(!(p&4095) && p>=ROOT && p-ROOT<sizeof tables);
    return tables[(p-ROOT)/4096];
}
bool pmm_frame_has_tag(uint64_t p,enum pmm_frame_tag tag) {
    return tag==PMM_FRAME_RESERVED && p>=SPARE && p-SPARE<4160ull*4096;
}

enum phase { IDLE, PREPARE, SPLIT, HIDDEN, REFILL, RESTORE, LOST };
static struct {
    uint64_t generation, original[RUNS];
    enum phase phase;
    unsigned flush,ack;
    bool validated;
} owner;
static bool intact(uint64_t gen) {
    return gen && gen==owner.generation && gen==guard.epoch && reserved_guard_identity(&guard) &&
        reserved_guard.state==VMM_GUARD_ACTIVE && reserved_guard.io_borrower==&owner &&
        owner.phase!=LOST && owner.phase!=IDLE && vmm_diagnostic_sole_kernel_root(ROOT) &&
        alias_inventory_cr4()==reserved_guard.cr4 && alias_inventory_efer()==reserved_guard.efer;
}

/* Additional host-only restrictions in the existing VMM mutation gate.
 * No public mutator during either transition. While hidden permit only a
 * preallocated unrelated mapping. Never permit creation or switching roots. */
static bool inspection_root_permits(enum reserved_mutation kind,uint64_t root) {
    return kind!=RESERVED_SWITCH && (!root || root==ROOT) && reserved_mutations==1 &&
        owner.phase==HIDDEN && owner.validated && owner.flush==owner.ack && intact(owner.generation);
}
/* The test allocator supplies one low control page and one scratch page
 * immediately beside each run. These have the same WB type as the direct map. */
static uint64_t neighbor(unsigned i) {
    return i==5 ? base(i)-4096 : base(i)+length(i)*4096ull;
}
static bool ordinary(uint64_t pa) {
    for(unsigned i=0;i<RUNS;i++)if(pa-base(i)<length(i)*4096ull)return false;
    if(pa==ORDINARY)return true;
    for(unsigned i=0;i<RUNS;i++)if(pa==neighbor(i))return true;
    return false;
}
static bool inspection_permits(enum reserved_mutation kind,uint64_t va,uint64_t pa,uint64_t flags) {
    if(va!=SCRATCH || flags&~(VMM_PAGE_NO_EXECUTE|VMM_PAGE_WRITABLE) ||
       tables[0][256]!=(frame(1)|3) || tables[1][0]!=(frame(2)|3) ||
       tables[2][0]!=(frame(3)|3))return false;
    uint64_t entry=tables[3][3];
    if(entry && !ordinary(entry&PAGE_MASK))return false;
    if(kind==RESERVED_MAP)return ordinary(pa);
    return (kind==RESERVED_REMOVE || kind==RESERVED_PROTECT) && entry;
}

static uint64_t *directory_entry(unsigned i) {
    return &tables[1][pdpt_index(DIRECT+base(i))];
}
static unsigned directory(unsigned i) {return 4+4*i;}
static unsigned first(unsigned i) {return pd_index(DIRECT+base(i));}
static uint64_t *small_leaf(unsigned i,unsigned p) {
    uint64_t va=DIRECT+base(i)+4096ull*p;
    unsigned j=pd_index(va)-first(i);
    assert(j<3);
    return &tables[directory(i)+1+j][pt_index(va)];
}

static void setup(void) {
    kernel_pml4=tables[0];
    kernel_cr3=test_cr3=ROOT;
    test_physical_bits=39;
    test_maxext=0x80000008;
    test_nx=(1u<<20)|(1u<<26);
    test_efer=(1ull<<10)|(1ull<<11);
    tables[0][256]=frame(1)|3;
    tables[1][0]=frame(2)|3;
    tables[2][0]=frame(3)|3;
    for(unsigned i=0;i<RUNS;i++) {
        assert(!*directory_entry(i) && first(i)<=509);
        *directory_entry(i)=(base(i)&PAGE_1G_MASK)|PAGE_LARGE|3;
    }
}
static bool acquire(void) {
    const struct vmm_physical_span table={GGTT,2048};
    if(!vmm_reserved_guard_begin_aperture_ports(&guard,ROOT,spare,2,39,ram,2,table,
        ports,sizeof ports/sizeof *ports,&census,&why))return false;
    owner.generation=guard.epoch;
    owner.phase=PREPARE;
    reserved_guard.io_borrower=&owner;
    return true;
}

/* Reject any new path to the split tables, including a large alias
 * elsewhere in this root. The only unrelated leaf is the scratch page. */
static bool fixed_paths(void) {
    for(unsigned j=0;j<512;j++) {
        if(tables[0][j]!=(j==256?(frame(1)|3):0) ||
           tables[2][j]!=(j==0?(frame(3)|3):0))return false;
        if(tables[3][j] && (j!=3 || !ordinary(tables[3][j]&PAGE_MASK)))return false;
        uint64_t entry=j==0?(frame(2)|3):0;
        for(unsigned i=0;i<RUNS;i++)if(j==pdpt_index(DIRECT+base(i))) {
            entry=(owner.phase==PREPARE || owner.phase==RESTORE)
                ? ((base(i)&PAGE_1G_MASK)|PAGE_LARGE|3) : (frame(directory(i))|3);
        }
        if(tables[1][j]!=entry)return false;
    }
    return true;
}

/* Use the production whole-root walker in batches under ONE barrier. */
static bool inventory(bool hidden) {
    if(!intact(owner.generation) || reserved_mutations ||
       !vmm_reserved_guard_check(&guard,&census,&why))return false;
    /* The table allocator owns these frames exclusively. Check for
     * prior aliases before use and for lingering references after merge. */
    if(owner.phase==PREPARE || owner.phase==RESTORE) {
        const struct vmm_physical_span pool={frame(4),TABLES-4};
        if(!vmm_diagnostic_kernel_physical_unmapped(ROOT,&pool,1,39,ram,2,&census,&why))return false;
    }
    if(!fixed_paths())return false;
    for(unsigned i=0;i<RUNS;i+=2) {
        struct vmm_physical_span q[2];
        struct vmm_alias_span aliases[2];
        for(unsigned j=0;j<2;j++) {
            q[j]=(struct vmm_physical_span){base(i+j),length(i+j)};
            aliases[j]=(struct vmm_alias_span){DIRECT+base(i+j),base(i+j),length(i+j)};
        }
        if(hidden) {
            if(!vmm_diagnostic_kernel_physical_unmapped(ROOT,q,2,39,ram,2,&census,&why))return false;
        } else {
            if(!vmm_diagnostic_unique_kernel_aliases(ROOT,aliases,2,39,ram,2,&census,NULL))return false;
            for(unsigned j=0;j<2;j++) {
                struct vmm_alias_observation a;
                if(!vmm_diagnostic_kernel_alias(ROOT,aliases[j].virtual_base,q[j].physical,q[j].pages,
                   39,&a,NULL) || a.user || !a.writable || a.no_execute || a.pat_index ||
                   a.leaf_sizes!=(owner.phase==SPLIT || owner.phase==REFILL ? 1u:4u))return false;
            }
        }
    }
    return intact(owner.generation);
}

/* Build all six replacement trees before publishing any. Reject unexpected
 * source attributes, including PAT, global and user access. The synthetic
 * leaves have no accessed/dirty transitions. Every split initially preserves
 * the mapping and permissions. Removal is a separate, later step. */
static bool plan(void) {
    if(!inventory(false))return false;
    for(unsigned i=0;i<RUNS;i++) {
        uint64_t start=base(i)&PAGE_1G_MASK;
        if(*directory_entry(i)!=(start|PAGE_LARGE|3))return false;
        owner.original[i]=*directory_entry(i);
        unsigned d=directory(i);
        for(unsigned j=0;j<512;j++) {
            uint64_t p=start+j*MIB2;
            if(j<first(i) || j>=first(i)+3)tables[d][j]=p|PAGE_LARGE|3;
            else {
                unsigned pt=d+1+j-first(i);
                tables[d][j]=frame(pt)|3;
                for(unsigned k=0;k<512;k++)tables[pt][k]=(p+k*4096ull)|3;
            }
        }
    }
    return true;
}

/* Separate software translation state for each private page. Check both
 * address and leaf size. A stale entry can survive even when its physical
 * address is unchanged. The shadow never authorizes a real CPU flush. */
static uint64_t cached[TOTAL];
static bool refresh(enum phase next) {
    unsigned index=0;
    for(unsigned i=0;i<RUNS;i++)for(unsigned j=0;j<length(i);j++,index++) {
        uint64_t p=base(i)+4096ull*j;
        uint64_t value=0;
        bool present=vmm_virt_to_phys_in_space(ROOT,DIRECT+p,&value);
        if(present)value|=(*directory_entry(i)&PAGE_LARGE)?2u:1u;
        /* Deliberately skip the final padding page in the second slot. */
        if(!owner.flush || fault!=15+owner.flush || index!=TOTAL-1)cached[index]=value;
        uint64_t expected=next==HIDDEN ? 0 :
            p | ((next==PREPARE || next==RESTORE)?2u:1u);
        if(cached[index]!=expected)return false;
    }
    return index==TOTAL;
}

/* The host cannot issue a native translation flush. Require a matching
 * modeled completion before changing permissions or retiring split tables. */
static bool change(enum phase next) {
    if(!intact(owner.generation) || reserved_mutations || next!=owner.phase+1 ||
       owner.flush!=owner.ack)return false;
    owner.validated=false;
    owner.phase=next;
    ++owner.flush;
    for(unsigned i=0;i<RUNS;i++) {
        if(next==SPLIT || next==RESTORE) {
            uint64_t branch=frame(directory(i))|3;
            if(*directory_entry(i)!=(next==SPLIT?owner.original[i]:branch))return false;
            *directory_entry(i)=next==SPLIT?branch:owner.original[i];
        } else for(unsigned p=0;p<length(i);p++) {
            uint64_t *leaf=small_leaf(i,p),value=(base(i)+4096ull*p)|3;
            if(*leaf!=(next==HIDDEN?value:0))return false;
            *leaf=next==HIDDEN?0:value;
        }
        if(i==2) {
            assert(!vmm_map_page_in_space(ROOT,SCRATCH,ORDINARY,0));
            if(fault==11 && next==HIDDEN)return false;
        }
    }
    if(fault==owner.flush || !refresh(next))return false;
    owner.ack=owner.flush;
    return inventory(next==HIDDEN);
}

/* Audit the identity and attributes of the split subtree too. A plain
 * translation comparison misses permission drift in a neighboring leaf. */
static bool split_shape(bool hidden) {
    for(unsigned i=0;i<RUNS;i++) {
        unsigned d=directory(i);
        if(*directory_entry(i)!=(frame(d)|3))return false;
        for(unsigned j=0;j<512;j++) {
            uint64_t p=(base(i)&PAGE_1G_MASK)+j*MIB2;
            if(j<first(i) || j>=first(i)+3) {
                if(tables[d][j]!=(p|PAGE_LARGE|3))return false;
                continue;
            }
            unsigned pt=d+1+j-first(i);
            if(tables[d][j]!=(frame(pt)|3))return false;
            for(unsigned k=0;k<512;k++) {
                uint64_t page=p+k*4096ull;
                bool absent=hidden && page-base(i)<4096ull*length(i);
                if(tables[pt][k]!=(absent?0:(page|3)))return false;
            }
        }
    }
    return true;
}
/* Check every address in the six original leaves, including neighbors. */
static bool translations(bool hidden) {
    if(owner.phase!=RESTORE && !split_shape(hidden))return false;
    unsigned holes=0;
    for(unsigned i=0;i<RUNS;i++) {
        uint64_t start=base(i)&PAGE_1G_MASK;
        for(uint64_t p=start;p<start+GIB;p+=4096) {
            uint64_t observed=0;
            bool missing=hidden && p-base(i)<4096ull*length(i);
            bool present=vmm_virt_to_phys_in_space(ROOT,DIRECT+p,&observed);
            if(present==missing || (present && observed!=p))return false;
            holes+=missing;
        }
    }
    return holes==(hidden?TOTAL:0);
}

static void competitors(void) {
    uint64_t out;
    assert(!vmm_create_address_space(&out) && !out);
    assert(!vmm_reserved_guard_close(&guard,&census,&why) && why.walk.reason==VMM_ALIAS_BUSY);
    assert(!vmm_map_page_in_space(ROOT+4096,SCRATCH,ORDINARY,0));
    assert(!vmm_map_page_in_space(ROOT,SCRATCH,ORDINARY,VMM_PAGE_USER));
    assert(!vmm_map_page_in_space(ROOT,SCRATCH,frame(7),0));
    for(unsigned i=0;i<RUNS;i++)for(unsigned p=0;p<length(i);p++) {
        uint64_t pa=base(i)+4096ull*p,va=DIRECT+pa;
        assert(!vmm_map_page_in_space(ROOT,SCRATCH,pa,0));
        assert(!vmm_ensure_page_in_space(ROOT,SCRATCH,pa,VMM_PAGE_WRITABLE));
        assert(!vmm_map_page(va,ORDINARY,VMM_PAGE_WRITABLE));
        assert(!vmm_protect_page_in_space(ROOT,va,VMM_PAGE_WRITABLE));
        assert(!vmm_unmap_page_in_space(ROOT,va,&out));
    }
    for(unsigned i=0;i<RUNS;i++) {
        assert(vmm_map_page_in_space(ROOT,SCRATCH,neighbor(i),VMM_PAGE_NO_EXECUTE));
        assert(vmm_unmap_page_in_space(ROOT,SCRATCH,&out) && out==neighbor(i));
    }
    for(unsigned p=0;p<2048;p++)
        assert(!vmm_map_page(SCRATCH,GGTT+4096ull*p,0));
    unsigned tested=0;
    for(unsigned g=0;g<CACHE_GROUPS;g++) {
        struct vmm_physical_span q[2];
        assert(cache_targets(g,q));
        for(unsigned j=0;j<2;j++)for(unsigned k=0;k<q[j].pages;k++) {
            uint64_t pa=q[j].physical+4096ull*k;
            assert(!vmm_ensure_page_in_space(ROOT,SCRATCH,pa,VMM_PAGE_WRITABLE));
            ++tested;
        }
    }
    assert(tested==CACHE_TARGET_PAGES);
    assert(vmm_map_page_in_space(ROOT,SCRATCH,ORDINARY,VMM_PAGE_WRITABLE));
    assert(vmm_protect_page_in_space(ROOT,SCRATCH,VMM_PAGE_NO_EXECUTE));
    assert(vmm_unmap_page_in_space(ROOT,SCRATCH,&out) && out==ORDINARY);
    assert(!reserved_mutations && !retire_count);
}

static bool restore(uint64_t gen) {
    if(!intact(gen) || owner.phase!=HIDDEN || owner.flush!=owner.ack ||
       !inventory(true) || !translations(true) || !change(REFILL) ||
       !translations(false) || !change(RESTORE) || !translations(false))return false;
    for(unsigned i=0;i<RUNS;i++)if(*directory_entry(i)!=owner.original[i])return false;
    reserved_guard.io_borrower=NULL;
    if(!vmm_reserved_guard_close(&guard,&census,&why))return false;
    owner.phase=IDLE;
    return true;
}
static bool run(void) {
    if(fault==5)tables[3][9]=base(5)|3;
    if(fault==6)*directory_entry(0)|=0x1000; /* large PAT selector */
    if(fault==13)tables[3][9]=frame(TABLES-1)|3;
    if(!plan() || !refresh(PREPARE) || !change(SPLIT) || !translations(false) || !change(HIDDEN))return false;
    if(!translations(true))return false;
    owner.validated=true;
    uint64_t generation=owner.generation;
    assert(!intact(generation-1) && !restore(generation-1));
    competitors();
    if(fault==7)tables[3][9]=(base(5)+4096ull*(length(5)-1))|3;
    if(fault==8)tables[3][9]=GGTT+2047*4096+3;
    if(fault==9)address_space_occupancy=1;
    if(fault==10)test_rflags|=512;
    if(fault==12)tables[3][9]=ports[1]|3;
    if(fault==14)tables[directory(0)][511]^=VMM_PAGE_WRITABLE;
    if(fault==15)tables[3][9]=frame(TABLES-1)|3;
    if(fault==20)tables[2][1]=ROOT|PAGE_LARGE|3;
    return restore(generation);
}

static bool exercise(void) {
    if(run())return true;
    owner.phase=LOST;
    return false;
}
int main(int argc,char **argv) {
    fault=argc==2?(unsigned)atoi(argv[1]):0;
    assert(fault<=20);
    setup();
    /* Exercise a real stale nonzero generation from another handle. */
    struct vmm_reserved_guard prior={0};
    assert(vmm_reserved_guard_begin(&prior,ROOT,spare,2,39,ram,2,&census,&why));
    assert(vmm_reserved_guard_close(&prior,&census,&why));
    assert(acquire() && prior.epoch && guard.epoch==prior.epoch+1);
    if(!exercise()) {
        assert(fault && reserved_guard.owner==&guard && reserved_guard.io_borrower==&owner);
        assert(owner.phase==LOST);
        if(fault<=4)assert(owner.flush==fault && owner.ack==fault-1);
        else if(fault>=16 && fault<=19)assert(owner.flush==fault-15 && owner.ack==fault-16);
        else if(fault<=6 || fault==13)assert(!owner.flush);
        else assert(owner.flush==2);
        assert(!restore(guard.epoch) && !vmm_reserved_guard_close(&guard,&census,&why));
        assert(!vmm_map_page_in_space(ROOT,SCRATCH,ORDINARY,0));
        printf("PASS pair VMM retained guard and tables on fault %u\n",fault);
        return 0;
    }
    assert(!fault && !reserved_guard.owner && owner.ack==4 && !retire_count);
    /* Positive controls after verified teardown. No host address is dereferenced. */
    assert(vmm_map_page_in_space(ROOT,SCRATCH,base(5),0));
    assert(vmm_unmap_page(SCRATCH,NULL));
    assert(vmm_map_page_in_space(ROOT,SCRATCH,GGTT,0));
    assert(vmm_unmap_page(SCRATCH,NULL));
    puts("PASS VMM hid 8320 pages, excluded 2048 GGTT pages and controls, preserved neighbors and restored 6 huge leaves");
}
