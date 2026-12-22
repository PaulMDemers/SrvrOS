/* Verify both the final request and the absence of a return from the
 * accessor. A matching low address or refusal detail alone cannot pass. */
enum chip_fault {
    CT_SKIP_SROM, CT_CHANGED_SROM, CT_TARGET, CT_SELECTOR, CT_SHORT, CT_EARLY, CT_EXTRA_CFG,
    CT_OFFSET, CT_ALIAS, CT_WIDTH, CT_STORE, CT_CONFIG, CT_NEXT, CT_DMA,
    CT_STALE_SROM, CT_DIRTY, CT_OK
};
static enum chip_fault ct_cut;

static void chip_select(void *os,unsigned off,unsigned n,unsigned value) {
    unsigned i=selectors++-22;
    assert(i<4 && n==4 && loads==94 && halfwords==1 && caps==10);
    assert(off==((i&1)?0x70u:0x80u));
    assert(value==((i&1)?0x18100000u:0x18000000u)+(i<2?4096u:0u));
    if(i==position) {
        switch(ct_cut) {
        case CT_TARGET:value^=0x1000;break;
        case CT_SELECTOR:off=(i&1)?0xac:0x70;break;
        case CT_SHORT:n=2;break;
        case CT_EARLY:(void)__real_osl_readl(aperture+0x28/4);abort();
        case CT_EXTRA_CFG:(void)__real_osl_pci_read_config(os,0xac,4);abort();
        default:break;
        }
    }
    __real_osl_pci_write_config(os,off,n,value);
}

static _Noreturn void chip_read(volatile uint32_t *p) {
    assert(selectors==26 && loads==95 && halfwords==1 && caps==10);
    assert(p==aperture+0x28/4 && !aperture[0x190/4]);
    unsigned total=0;
    unsigned long pa=0;
    switch(ct_cut) {
    case CT_OFFSET:(void)__real_osl_readl(p+1);break;
    case CT_ALIAS:(void)__real_osl_readl((volatile uint32_t *)((uintptr_t)p+(1ull<<32)));break;
    case CT_WIDTH:(void)__real_osl_readw((volatile uint16_t *)p);break;
    case CT_STORE:osl_writel(1,p);break;
    case CT_CONFIG:__real_osl_pci_write_config(NULL,0x28,4,0);break;
    case CT_NEXT:__real_osl_pci_write_config(NULL,0x80,4,0x18001000);break;
    case CT_DMA:(void)osl_dma_alloc_consistent(NULL,4096,12,&total,&pa);break;
    case CT_STALE_SROM:(void)__real_osl_readl(aperture+0x190/4);break;
    case CT_DIRTY:p[1]=1;(void)__real_osl_readl(p);break;
    case CT_OK:(void)__real_osl_readl(p);break;
    default:break;
    }
    abort(); /* Even a zero or all-ones reply is a test failure. */
}

static void chip_case(const struct limine_memmap_response *map) {
    injection=COMPLETE;
    cut=RETURN_OK;
    pi_cut=PI_OK;
    sr_cut=SR_OK;
    const struct pro112_stop_receipt *r=pro112_chipcontrol_once(map,chip_sample,erom_sample,words,76,
                                                               cc_sample,5,pi_sample);
    assert(r && !pro112_chipcontrol_once(map,chip_sample,erom_sample,words,76,cc_sample,5,pi_sample));
    assert(!pro112_owner_once(map) && writes==1 && ep[0x80/4]==0x18001000 &&
           ep[0x70/4]==0x18101000 && ep[0xac/4]==0x20010);
    assert(r->entered && r->interrupted && !r->timed_out && r->scrubbed && r->exit_unmapped && r->exit_stable);
    assert(r->expected_stop==(ct_cut==CT_OK));
    assert(r->unexpected==(ct_cut==CT_CHANGED_SROM || ct_cut==CT_DIRTY));
    assert(r->srom_reads==(ct_cut!=CT_SKIP_SROM) && r->completed_reads==94+r->srom_reads);
    unsigned steps=ct_cut<=CT_CHANGED_SROM?0:ct_cut<=CT_EXTRA_CFG?position:4;
    assert(r->core_steps==18+steps && r->allocated==3088 && r->peak==7264 && !r->timers);
    assert(r->chipcontrol_width==(ct_cut==CT_OK || ct_cut==CT_DIRTY?4u:0u));
    if(ct_cut==CT_ALIAS || ct_cut==CT_WIDTH || ct_cut==CT_STORE || ct_cut==CT_CONFIG ||
       ct_cut==CT_EARLY || ct_cut==CT_OK)assert(r->detail==0x28);
    if(ct_cut==CT_OK) {
        assert(r->requests==26 && selectors==26 && r->refused==2 && r->callbacks==144);
        assert(r->simulated_window==0x18000000 && r->simulated_wrapper==0x18100000);
    }
}

static void chip_faults(const struct limine_memmap_response *map) {
    unsigned cases=0;
    for(ct_cut=CT_SKIP_SROM;ct_cut<=CT_OK;ct_cut++) {
        unsigned count=ct_cut>=CT_TARGET && ct_cut<=CT_EXTRA_CFG?4:1;
        for(position=0;position<count;position++) {
            pid_t pid=fork();
            assert(pid>=0);
            if(!pid) { chip_case(map);_exit(0); }
            int status;
            assert(waitpid(pid,&status,0)==pid);
            if(!WIFEXITED(status) || WEXITSTATUS(status)) {
                fprintf(stderr,"ChipControl case %u position %u failed\n",ct_cut,position);
                abort();
            }
            cases++;
        }
    }
    printf("PASS %u ChipControl faults and exact read refusal without a reply\n",cases-1);
}
