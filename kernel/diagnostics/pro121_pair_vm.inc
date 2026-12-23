/* Disposable Q35, one or two CPUs, CPU0 interrupts off, synthetic BAR only. The six
 * independently allocated runs share one guest 1 GiB direct-map leaf.
 * No hardware rights, PMM reuse or unguarded alias during the split. */
#if !defined(SRVROS_PRO121_PAIR_VM) || defined(SRVROS_PRO121_SCHEDULE_VM) || defined(SRVROS_PRO121_ACTIVE_VM)
#error Private pair requires its standalone diagnostic guest
#endif
#if defined(SRVROS_PRO121_PAIR_IPI_VM) != defined(SRVROS_PRO121_SMP_VM) || defined(SRVROS_PRO121_PAIR_IPI_VM) != defined(SRVROS_PRO121_IPI_VM)
#error Only the dedicated pair IPI profile may run this guest with two CPUs
#endif
extern volatile struct limine_executable_cmdline_request executable_cmdline_request;
#define PAIR_HIGH (1ull<<32)
#define PAIR_STRIDE (16ull<<20)
#define PAIR_AD 0x60ull
enum { PAIR_RUNS=6, PAIR_TABLES=1+3*PAIR_RUNS, PAIR_PAGES=8320 };
static struct {
    uint64_t epoch,original,pool,free;
    uint64_t *parent,*pd;
    unsigned clears,refills;
    bool late,restored;
} pair_vm;
static unsigned run_length(unsigned i) {return i%3==2?1360:1400;}
static uint64_t run_start(unsigned i) {return PAIR_HIGH+(i+1)*PAIR_STRIDE+4096;}
static uint64_t direct(uint64_t p) {return (uint64_t)pmm_phys_to_virt(p);}
static void pair_context(void) {
    CHECK(reserved_guard_identity(&guard) && guard.epoch==pair_vm.epoch &&
          reserved_guard.io_borrower==&serial && reserved_guard.state==VMM_GUARD_ACTIVE &&
          !reserved_mutations && vmm_diagnostic_sole_kernel_root(kernel_cr3) &&
          (cr0()&65536) && alias_inventory_cr4()==reserved_guard.cr4 &&
          alias_inventory_efer()==reserved_guard.efer && uc());
}
static void pair_hold(void) {
    pair_context();
    CHECK(vmm_reserved_guard_check(&guard,&inventory,&detail));
    CHECK(pmm_frames_have_tag(pair_vm.pool,PAIR_TABLES,PMM_FRAME_PAGE_TABLE));
    for(unsigned i=0;i<PAIR_RUNS;i++)
        CHECK(pmm_frames_have_tag(run_start(i)-4096,run_length(i)+2,PMM_FRAME_GENERAL));
    CHECK(pmm_free_frames()+PAIR_TABLES+PAIR_PAGES+2*PAIR_RUNS==pair_vm.free);
}
static bool pair_aliases(unsigned size) {
    pair_hold();
    for(unsigned i=0;i<PAIR_RUNS;i+=2) {
        struct vmm_alias_span q[2];
        struct vmm_physical_span absent[2];
        for(unsigned j=0;j<2;j++) {
            uint64_t p=run_start(i+j);
            unsigned pages=run_length(i+j);
            q[j]=(struct vmm_alias_span){direct(p),p,pages};
            absent[j]=(struct vmm_physical_span){p,pages};
        }
        if(!size) {
            if(!vmm_diagnostic_kernel_physical_unmapped(kernel_cr3,absent,2,bits,ram,count,&inventory,&detail))
                return false;
            continue;
        }
        if(!vmm_diagnostic_unique_kernel_aliases(kernel_cr3,q,2,bits,ram,count,&inventory,NULL))return false;
        for(unsigned j=0;j<2;j++) {
            struct vmm_alias_observation a;
            if(!vmm_diagnostic_kernel_alias(kernel_cr3,q[j].virtual_base,q[j].physical,q[j].pages,bits,&a,NULL)
               || a.leaf_sizes!=size || !a.writable || a.user || a.no_execute || a.pat_index)return false;
        }
    }
    return true;
}
static void pair_pool(void) {
    struct vmm_alias_span q={direct(pair_vm.pool),pair_vm.pool,PAIR_TABLES};
    CHECK(vmm_diagnostic_unique_kernel_aliases(kernel_cr3,&q,1,bits,ram,count,&inventory,NULL));
    struct vmm_alias_observation a;
    CHECK(vmm_diagnostic_kernel_alias(kernel_cr3,q.virtual_base,q.physical,q.pages,bits,&a,NULL));
    CHECK(a.writable && !a.user && !a.pat_index);
}
static uint64_t *pair_parent(void) {
    uint64_t va=direct(PAIR_HIGH),entry=kernel_pml4[pml4_index(va)];
    CHECK((entry&(PAGE_LARGE|3))==3 && alias_inventory_ram(ram,count,entry&PAGE_MASK,4096));
    return &entry_table(entry)[pdpt_index(va)];
}
static uint64_t *pair_leaf(uint64_t p) {
    unsigned d=pd_index(direct(p));
    CHECK((pair_vm.pd[d]&~PAIR_AD)==((pair_vm.pool+4096ull*(1+(d/8-1)*3+d%8))|3));
    return &entry_table(pair_vm.pd[d])[pt_index(direct(p))];
}
static void pair_contents(bool fill,bool neighbors_only) {
    for(unsigned i=0;i<PAIR_RUNS;i++) {
        unsigned n=run_length(i);
        for(unsigned j=0;j<n+2;j++) {
            if(neighbors_only && j && j<=n)continue;
            uint64_t p=run_start(i)-4096+4096ull*j;
            volatile uint64_t *v=pmm_phys_to_virt(p);
            for(unsigned k=0;k<512;k++) {
                uint64_t want=0x121bda0000000000ull^(p+8ull*k);
                if(fill)v[k]=want;
                else CHECK(v[k]==want);
            }
        }
    }
}
/* Start with identical translations at the new page size. Keep A/D
 * conservatively set on the split leaves and preserve the warmed parent. */
static void pair_plan(void) {
    CHECK(!(direct(PAIR_HIGH)&((1ull<<30)-1)) && !(reserved_guard.cr4&(1ull<<17)));
    pair_vm.parent=pair_parent();
    pair_vm.original=__atomic_load_n(pair_vm.parent,__ATOMIC_ACQUIRE);
    CHECK(pair_vm.original==(PAIR_HIGH|PAGE_LARGE|3|PAIR_AD));
    pair_vm.pd=pmm_phys_to_virt(pair_vm.pool);
    for(unsigned d=0;d<512;d++) {
        uint64_t p=PAIR_HIGH+((uint64_t)d<<21);
        pair_vm.pd[d]=p|PAGE_LARGE|3|PAIR_AD;
        if(d<8 || d/8>PAIR_RUNS || d%8>=3)continue;
        uint64_t pt=pair_vm.pool+4096ull*(1+(d/8-1)*3+d%8);
        uint64_t *leaf=pmm_phys_to_virt(pt);
        for(unsigned j=0;j<512;j++)leaf[j]=(p+4096ull*j)|3|PAIR_AD;
        pair_vm.pd[d]=pt|0x23;
    }
}
static void pair_size(bool split) {
    pair_hold();
    uint64_t branch=pair_vm.pool|0x23;
    uint64_t old=split?pair_vm.original:branch;
    CHECK(pair_vm.parent==pair_parent());
    CHECK(__atomic_compare_exchange_n(pair_vm.parent,&old,split?branch:pair_vm.original,
                                      false,__ATOMIC_SEQ_CST,__ATOMIC_SEQ_CST));
    /* PCID and global leaf attributes refused. Flush every non-global
     * translation, including all smaller entries before retiring tables. */
    write_cr3(kernel_cr3);
    pair_context();
    CHECK(*pair_parent()==(split?branch:pair_vm.original));
}
/* Compare every leaf, including the untouched portions of the final
 * 2 MiB region of each run, before publishing or collapsing the branch. */
static void pair_shape(bool hidden) {
    for(unsigned d=0;d<512;d++) {
        uint64_t p=PAIR_HIGH+((uint64_t)d<<21);
        if(d<8 || d/8>PAIR_RUNS || d%8>=3) {
            CHECK(pair_vm.pd[d]==(p|PAGE_LARGE|3|PAIR_AD));
            continue;
        }
        unsigned i=d/8-1;
        uint64_t *leaf=pair_leaf(p);
        for(unsigned j=0;j<512;j++) {
            uint64_t pa=p+4096ull*j;
            bool hole=hidden && pa-run_start(i)<4096ull*run_length(i);
            CHECK(leaf[j]==(hole?0:(pa|3|PAIR_AD)));
        }
    }
}
static void pair_fault(uint64_t va) {
    CHECK(pro121_window_read(va)==1);
    CHECK(pro121_absent_write(va)==1);
}
#ifdef SRVROS_PRO121_PAIR_IPI_VM
#include "pro121_pair_peer.inc"
#endif
static void pair_change(bool remove,bool short_run) {
    pair_hold();
    for(unsigned i=0;i<PAIR_RUNS;i++) {
        for(unsigned j=0;j<run_length(i);j++) {
            uint64_t p=run_start(i)+4096ull*j,va=direct(p);
            uint64_t value=p|3|PAIR_AD,old=remove?value:0;
            if(short_run && i==PAIR_RUNS-1 && j==run_length(i)-1)continue;
            if(remove)CHECK(*(volatile uint64_t *)va==(0x121bda0000000000ull^p));
#ifdef SRVROS_PRO121_PAIR_IPI_VM
            bool probe=remove && !j && (i==0 || i==3);
            if(probe)pair_prime_probe(i/3);
#endif
            CHECK(__atomic_compare_exchange_n(pair_leaf(p),&old,remove?0:value,
                                              false,__ATOMIC_SEQ_CST,__ATOMIC_SEQ_CST));
#ifdef SRVROS_PRO121_PAIR_IPI_VM
            if(probe)pair_sample_probe(i/3);
#endif
            invlpg(va);
            if(remove) {
                pair_fault(va);
                ++pair_vm.clears;
            } else {
                CHECK(*(volatile uint64_t *)va==(0x121bda0000000000ull^p));
                ++pair_vm.refills;
            }
        }
        pair_context();
    }
}
static _Noreturn void pair_short(bool remove) {
    uint64_t last=run_start(5)+(run_length(5)-1)*4096ull;
    const struct vmm_physical_span q={last,1};
    pair_hold();
    CHECK(!vmm_reserved_guard_close(&guard,&inventory,&detail));
    CHECK(!vmm_map_page_in_space(kernel_cr3,OTHER,last,RW));
    CHECK(*pair_parent()==(pair_vm.pool|0x23));
    if(remove) {
        CHECK(pair_vm.clears==PAIR_PAGES-1 && !pair_vm.refills);
        CHECK(!vmm_diagnostic_kernel_physical_unmapped(kernel_cr3,&q,1,bits,ram,count,&inventory,&detail));
        CHECK(detail.walk.reason==VMM_ALIAS_PRESENT && detail.virtual_base==direct(last));
        stop(18,"REFUSED incomplete removal, pair retained\n");
    }
    CHECK(pair_vm.clears==PAIR_PAGES && pair_vm.refills==PAIR_PAGES-1);
    CHECK(vmm_diagnostic_kernel_physical_unmapped(kernel_cr3,&q,1,bits,ram,count,&inventory,&detail));
    pair_fault(direct(last));
    stop(18,"REFUSED incomplete restoration, pair retained\n");
}
extern volatile struct limine_executable_cmdline_request executable_cmdline_request;
static void pair_hide(void) {
    CHECK(executable_cmdline_request.response && executable_cmdline_request.response->cmdline);
    const char *arg=executable_cmdline_request.response->cmdline;
    bool cut=arg[0]=='1' && !arg[1],late=arg[0]=='2' && !arg[1];
#ifdef SRVROS_PRO121_PAIR_IPI_VM
    pair_profile(arg,cut || late);
#else
    CHECK(!*arg || cut || late);
#endif
    pair_vm.late=late;
    CHECK(!reserved_guard.io_borrower && reserved_guard_identity(&guard));
    reserved_guard.io_borrower=&serial;
    pair_vm.epoch=guard.epoch;
#ifdef SRVROS_PRO121_PAIR_IPI_VM
    pair_prepare_high();
#endif
    pair_vm.free=pmm_free_frames();
    pair_vm.pool=pmm_alloc_frames_above_tagged(PAIR_TABLES,0x2000000,PMM_FRAME_PAGE_TABLE);
    CHECK(pair_vm.pool && pair_vm.pool+PAIR_TABLES*4096ull<=PAIR_HIGH);
    for(unsigned i=0;i<PAIR_RUNS;i++) {
        uint64_t first=run_start(i)-4096;
        CHECK(pmm_alloc_frames_above_tagged(run_length(i)+2,first,PMM_FRAME_GENERAL)==first);
    }
    pair_pool();
    CHECK(pair_aliases(4));
    pair_contents(true,false);
    pair_plan();
    pair_shape(false);
#ifdef SRVROS_PRO121_PAIR_IPI_VM
    pair_sync(PAIR_PRIME);
#endif
    pair_size(true);
#ifdef SRVROS_PRO121_PAIR_IPI_VM
    pair_sync(PAIR_SPLIT);
#endif
    CHECK(pair_aliases(1));
    pair_contents(false,false);
    trace("PASS shared 1 GiB leaf split, 6 high runs, 19 table frames\n");
    pair_change(true,cut);
    if(!pair_aliases(0)) {
        CHECK(cut);
        pair_short(true);
    }
    CHECK(!cut && pair_vm.clears==PAIR_PAGES);
#ifdef SRVROS_PRO121_PAIR_IPI_VM
    pair_sync(PAIR_HIDE);
#endif
    pair_shape(true);
    pair_contents(false,true);
    CHECK(!vmm_reserved_guard_close(&guard,&inventory,&detail));
    for(unsigned i=0;i<PAIR_RUNS;i++)for(unsigned j=0;j<run_length(i);j++) {
        uint64_t p=run_start(i)+4096ull*j;
        CHECK(!vmm_map_page_in_space(kernel_cr3,OTHER,p,RW));
        CHECK(!vmm_map_page_in_space(kernel_cr3,direct(p),frames[3],RW));
    }
    pair_fault(SLOT);
    trace("PASS 8320 absent reads and 8320 absent writes, 12 neighbors intact\n");
    CHECK(serial==3 && !completed);
    pair_scanning=true;
}
static void pair_restore(void) {
    CHECK(pair_scanning && !pair_reading && serial==4099 && completed==4096);
    pair_scanning=false;
#ifdef SRVROS_PRO121_PAIR_IPI_VM
    pair_sync(PAIR_RECHECK);
#endif
    pair_shape(true);
    CHECK(pair_aliases(0));
    pair_contents(false,true);
    trace("PASS 4096 read-only GGTT visits with both buffers absent, write and revocation faults verified\n");
    pair_change(false,pair_vm.late);
    if(!pair_aliases(1)) {
        CHECK(pair_vm.late);
        pair_short(false);
    }
    CHECK(!pair_vm.late && pair_vm.refills==PAIR_PAGES);
#ifdef SRVROS_PRO121_PAIR_IPI_VM
    pair_sync(PAIR_REFILL);
#endif
    pair_shape(false);
    pair_contents(false,false);
    pair_size(false);
#ifdef SRVROS_PRO121_PAIR_IPI_VM
    pair_sync(PAIR_MERGE);
    CHECK(pair_release_ready());
#endif
    CHECK(pair_aliases(4));
    pair_pool();
    pair_contents(false,false);
    CHECK(*pair_parent()==pair_vm.original);
    pair_vm.restored=true;
    reserved_guard.io_borrower=NULL;
    trace("PASS 8320 refills, 1 GiB leaf restored, all private and neighbor bytes verified\n");
}
static void pair_free(void) {
#ifdef SRVROS_PRO121_PAIR_IPI_VM
    CHECK(pair_release_ready());
#endif
    CHECK(!reserved_guard.owner && pair_vm.restored && *pair_parent()==pair_vm.original);
    for(unsigned i=0;i<PAIR_RUNS;i++)pmm_free_frame_range(run_start(i)-4096,run_length(i)+2);
    pmm_free_frame_range(pair_vm.pool,PAIR_TABLES);
    CHECK(pmm_free_frames()==pair_vm.free);
    trace("PASS pair and split-table PMM baseline restored\n");
}
