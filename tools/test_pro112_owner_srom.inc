/* Continue the wrapped STA run after the Gen2 halfword. Check the
 * driver calls independently of the owner's fixed selector table. */
enum srom_fault {
    SR_SHORT_INPUT, SR_LONG_INPUT, SR_INPUT, SR_SKIP_PI, SR_PI_CHANGED,
    SR_TARGET, SR_SELECTOR, SR_SHORT, SR_EARLY, SR_CFG,
    SR_ADDRESS, SR_ALIAS, SR_WIDTH, SR_STORE, SR_DMA, SR_STALE_PI,
    SR_CHANGED, SR_REPEAT, SR_RETIRED, SR_NEIGHBOR, SR_NEXT, SR_OK
};
static enum srom_fault sr_cut;

#include "test_pro112_owner_chipstop.inc"

static void srom_select(void *os,unsigned off,unsigned n,unsigned value) {
    if((chipstop || chipreply) && selectors>=22) { chip_select(os,off,n,value);return; }
    static const unsigned pages[]={4,1,0,1};
    unsigned i=selectors++-16;
    assert(i<=6 && n==4 && loads==(i==6?94u:93u) && halfwords==1 && caps==10);
    assert(off==((i&1)?0x70u:0x80u));
    assert(value==((i&1)?0x18100000u:0x18000000u)+4096*pages[i/2]);
    if(i==position) {
        switch(sr_cut) {
        case SR_TARGET:value^=0x1000;break;
        case SR_SELECTOR:off=(i&1)?0xac:0x70;break;
        case SR_SHORT:n=2;break;
        case SR_EARLY:(void)__real_osl_readl(aperture+0x190/4);abort();
        case SR_CFG:(void)__real_osl_pci_read_config(os,0xac,4);abort();
        default:break;
        }
    }
    if(i==6 && sr_cut==SR_NEXT)value=0x18004000;
    __real_osl_pci_write_config(os,off,n,value);
    assert(i<6);
}

static uint32_t srom_load(volatile uint32_t *p) {
    assert(selectors==22 && loads==94 && halfwords==1 && p==aperture+0x190/4);
    assert(!aperture[0x800/4]);
    unsigned total=0;
    unsigned long pa=0;
    switch(sr_cut) {
    case SR_ADDRESS:(void)__real_osl_readl(p+1);abort();
    case SR_ALIAS:(void)__real_osl_readl((volatile uint32_t *)((uintptr_t)p+(1ull<<32)));abort();
    case SR_WIDTH:(void)__real_osl_readw((volatile uint16_t *)p);abort();
    case SR_STORE:osl_writel(cc_sample[4],p);abort();
    case SR_DMA:(void)osl_dma_alloc_consistent(NULL,4096,12,&total,&pa);abort();
    case SR_STALE_PI:(void)__real_osl_readw((volatile uint16_t *)(aperture+0x800/4));abort();
    case SR_CHANGED:*p^=1;break;
    default:break;
    }
    if((chipstop || chipreply) && ct_cut==CT_SKIP_SROM) { __real_osl_pci_write_config(NULL,0x80,4,0x18001000);abort(); }
    uint32_t control=__real_osl_readl(p);
    if((chipstop || chipreply) && ct_cut==CT_CHANGED_SROM)*p^=1;
    assert(control==cc_sample[4] && control==0x23);
    if(sr_cut==SR_REPEAT) { (void)__real_osl_readl(p);abort(); }
    if(sr_cut==SR_RETIRED)*p^=1;
    if(sr_cut==SR_NEIGHBOR)p[1]=1;
    return control;
}

static void srom_case(const struct limine_memmap_response *map) {
    injection=COMPLETE;
    cut=RETURN_OK;
    pi_cut=PI_OK;
    if(sr_cut==SR_INPUT)cc_sample[4]^=1u<<position;
    unsigned count=sr_cut==SR_SHORT_INPUT?4:sr_cut==SR_LONG_INPUT?6:5;
    const struct pro112_stop_receipt *r=pro112_srom_once(map,chip_sample,erom_sample,words,76,
                                                        cc_sample,count,pi_sample);
    assert(r && !pro112_srom_once(map,chip_sample,erom_sample,words,76,cc_sample,5,pi_sample));
    assert(!pro112_owner_once(map) && r->expected_stop==(sr_cut==SR_OK));
    assert(writes==1 && ep[0x80/4]==0x18001000 && ep[0x70/4]==0x18101000 && ep[0xac/4]==0x20010);
    if(sr_cut<=SR_INPUT) {
        assert(!r->entered && !r->callbacks && !walks && !reads && !ecam && !selectors && !loads);
        return;
    }
    assert(r->entered && r->interrupted && !r->timed_out && r->scrubbed && r->exit_unmapped && r->exit_stable);
    assert(r->rom_reads==87 && r->cc_reads==4 && r->pci_header==0x20010 && !r->timers);
    assert(r->unexpected==(sr_cut==SR_PI_CHANGED || sr_cut==SR_CHANGED ||
                           sr_cut==SR_RETIRED || sr_cut==SR_NEIGHBOR));
    assert(r->pi_reads==(sr_cut!=SR_SKIP_PI) && r->srom_reads==(sr_cut>=SR_REPEAT));
    unsigned steps=sr_cut<=SR_PI_CHANGED?0:sr_cut<=SR_CFG?position:6;
    assert(r->core_steps==12+steps);
    assert(r->allocated==(steps<4?2320u:3088u) && r->peak==(steps<4?2360u:7264u));
    if(sr_cut==SR_OK) {
        assert(selectors==23 && r->requests==23 && r->offset==0x80 && r->value==0x18001000);
        assert(r->srom_control==0x23 && r->cfg_reads==24 && r->callbacks==141);
    }
}

static void srom_faults(const struct limine_memmap_response *map) {
    unsigned cases=0;
    for(sr_cut=SR_SHORT_INPUT;sr_cut<=SR_OK;sr_cut++) {
        unsigned count=sr_cut==SR_INPUT?32:sr_cut>=SR_TARGET && sr_cut<=SR_CFG?6:1;
        for(position=0;position<count;position++) {
            pid_t pid=fork();
            assert(pid>=0);
            if(!pid) { srom_case(map);_exit(0); }
            int status;
            assert(waitpid(pid,&status,0)==pid);
            if(!WIFEXITED(status) || WEXITSTATUS(status)) {
                fprintf(stderr,"serial ROM control case %u position %u failed\n",sr_cut,position);
                abort();
            }
            cases++;
        }
    }
    printf("PASS %u serial ROM control faults and independent selectors and dword reply\n",cases-1);
}
