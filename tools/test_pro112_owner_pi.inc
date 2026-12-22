/* Private Gen2 fault runs. Independently derive pages from the core
 * indices and check the value returned through the real 16-bit accessor. */
extern uint16_t __real_osl_readw(volatile uint16_t *);
extern unsigned __real_osl_pci_read_config(void *,unsigned,unsigned);
extern void osl_writew(uint16_t,volatile uint16_t *);
enum pi_fault {
    PI_INPUT, PI_TARGET, PI_SELECTOR, PI_SHORT, PI_EARLY, PI_CFG, PI_SKIP,
    PI_ADDRESS, PI_ALIAS, PI_WIDTH, PI_STORE, PI_DMA, PI_CORRUPT,
    PI_REPEAT, PI_RETIRED, PI_NEIGHBOR, PI_NEXT, PI_OK
};
static enum pi_fault pi_cut;
static unsigned caps,halfwords;

#include "test_pro112_owner_srom.inc"

static void pi_select(void *os,unsigned off,unsigned n,unsigned value) {
    if(srom && selectors>=16) { srom_select(os,off,n,value);return; }
    unsigned i=selectors++-4;
    assert(i<=12 && n==4 && loads==93 && halfwords==(i==12));
    assert(caps==(i<10?0u:10u));
    unsigned page=i<10?i/2:i<12?3:4;
    assert(off==((i&1)?(i==11?0x70u:0xacu):0x80u));
    assert(value==((i&1)?0x18100000u:0x18000000u)+4096*page);
    if(i==position) {
        switch(pi_cut) {
        case PI_TARGET:value^=0x1000;break;
        case PI_SELECTOR:off=off==0x70?0xac:0x70;break;
        case PI_SHORT:n=2;break;
        case PI_EARLY:(void)__real_osl_readw((volatile uint16_t *)(aperture+0x800/4));abort();
        default:break;
        }
    }
    if(i==12 && pi_cut==PI_NEXT)value=0x18001000;
    __real_osl_pci_write_config(os,off,n,value);
    assert(i<12);
}

unsigned __wrap_osl_pci_read_config(void *os,unsigned off,unsigned n) {
    if(!gen2 || selectors<4)return __real_osl_pci_read_config(os,off,n);
    static const unsigned offsets[]={12,4,0x34,0x48,0x48,0x58,0x58,0x68,0x68,0xac};
    unsigned i=caps++;
    assert(selectors==14 && i<10 && n==4 && off==offsets[i]);
    if(i==position && pi_cut==PI_CFG) { (void)__real_osl_pci_read_config(os,0x70,4);abort(); }
    if(i==position && pi_cut==PI_SKIP) { __real_osl_pci_write_config(os,0x80,4,0x18003000);abort(); }
    unsigned value=__real_osl_pci_read_config(os,off,n);
    assert(value==ep[off/4] && (off!=0xac || value==0x20010));
    return value;
}

uint16_t __wrap_osl_readw(volatile uint16_t *p) {
    if(!gen2)return __real_osl_readw(p);
    if(d11pair && halfwords)return d11_shadow_request(p);
    assert(selectors==16 && loads==93 && caps==10 && !halfwords++);
    assert((uintptr_t)p==(uintptr_t)aperture+0x800);
    unsigned total=0;
    unsigned long pa=0;
    switch(pi_cut) {
    case PI_ADDRESS:(void)__real_osl_readw(p+1);abort();
    case PI_ALIAS:(void)__real_osl_readw((volatile uint16_t *)((uintptr_t)p+(1ull<<32)));abort();
    case PI_WIDTH:(void)__real_osl_readl(aperture+0x800/4);abort();
    case PI_STORE:osl_writew(pi_sample,p);abort();
    case PI_DMA:(void)osl_dma_alloc_consistent(NULL,4096,12,&total,&pa);abort();
    case PI_CORRUPT:*p^=1;break;
    default:break;
    }
    if(srom && sr_cut==SR_SKIP_PI) { __real_osl_pci_write_config(NULL,0x80,4,0x18004000);abort(); }
    uint16_t word=__real_osl_readw(p);
    if(srom && sr_cut==SR_PI_CHANGED)*p^=1;
    assert(word==pi_sample && word==0x3801);
    if(pi_cut==PI_REPEAT) { (void)__real_osl_readw(p);abort(); }
    if(pi_cut==PI_RETIRED)*p^=1;
    if(pi_cut==PI_NEIGHBOR)p[1]=1;
    return word;
}

static void pi_case(const struct limine_memmap_response *map) {
    injection=COMPLETE;
    cut=RETURN_OK;
    if(pi_cut==PI_INPUT)pi_sample^=1u<<position;
    const struct pro112_stop_receipt *r=pro112_pciepi_once(map,chip_sample,erom_sample,words,76,cc_sample,4,pi_sample);
    assert(r && !pro112_pciepi_once(map,chip_sample,erom_sample,words,76,cc_sample,4,pi_sample));
    assert(!pro112_owner_once(map) && r->expected_stop==(pi_cut==PI_OK));
    assert(writes==1 && ep[0x80/4]==0x18001000 && ep[0x70/4]==0x18101000 && ep[0xac/4]==0x20010);
    if(pi_cut==PI_INPUT) {
        assert(!r->entered && !r->callbacks && !walks && !reads && !ecam && !selectors && !loads);
        return;
    }
    assert(r->entered && r->interrupted && !r->timed_out && r->scrubbed && r->exit_unmapped && r->exit_stable);
    assert(r->rom_reads==87 && r->cc_reads==4 && r->pci_header==0x20010 && !r->timers);
    assert(r->unexpected==(pi_cut==PI_CORRUPT || pi_cut==PI_RETIRED || pi_cut==PI_NEIGHBOR));
    unsigned steps=pi_cut<=PI_EARLY?position:pi_cut<=PI_SKIP?10:12;
    assert(r->core_steps==steps && r->pi_reads==(pi_cut>=PI_REPEAT));
    assert(r->allocated==(pi_cut<=PI_EARLY && position<10?2008u:2320u));
    if(pi_cut==PI_OK) {
        assert(selectors==17 && r->requests==17 && r->offset==0x80 && r->value==0x18004000);
        assert(r->pi_word==0x3801 && r->cfg_reads==24 && r->callbacks==134);
    }
}

static void pi_faults(const struct limine_memmap_response *map) {
    unsigned cases=0;
    for(pi_cut=PI_INPUT;pi_cut<=PI_OK;pi_cut++) {
        unsigned count=pi_cut==PI_INPUT?16:pi_cut<=PI_EARLY?12:pi_cut<=PI_SKIP?10:1;
        for(position=0;position<count;position++) {
            pid_t pid=fork();
            assert(pid>=0);
            if(!pid) { pi_case(map);_exit(0); }
            int status;
            assert(waitpid(pid,&status,0)==pid);
            if(!WIFEXITED(status) || WEXITSTATUS(status)) {
                fprintf(stderr,"Gen2 case %u position %u failed\n",pi_cut,position);
                abort();
            }
            cases++;
        }
    }
    printf("PASS %u Gen2 faults and independent selectors, PCI replies and 16-bit shadow read\n",cases-1);
}
