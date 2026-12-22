/* Private replay only. Check the actual STA calls before injecting one
 * error. Neither the regular replay nor the kernel objects use link wraps. */
extern void __real_osl_pci_write_config(void *,unsigned,unsigned,unsigned);
enum return_fault {
    NO_CC, SHORT_CC, LONG_CC, WRONG_CC, BAD_RETURN, NO_WRAPPER, DIRECT_GEN2,
    WRONG_WRAPPER, SHORT_WRAPPER, COMMAND_WRITE, REPEAT_WRAPPER,
    CC_ADDRESS, CC_ALTER, CC_WIDTH, CC_WRITE, CC_DMA, CC_EARLY, CC_EXTRA,
    CC_RETIRED, NEXT_WINDOW, RETURN_OK
};
static enum return_fault cut;
static unsigned selectors;
static const unsigned cc_offsets[]={0x2c,4,0xac,0x604};

#include "test_pro112_owner_pi.inc"

void __wrap_osl_pci_write_config(void *os,unsigned off,unsigned n,unsigned value) {
    if(gen2 && selectors>=4) { pi_select(os,off,n,value);return; }
    if(returning) {
        static const unsigned targets[]={0x18000000,0x1810a000,0x18000000,0x18100000,0x18000000};
        static const unsigned prior[]={0,2,89,89,93};
        unsigned i=selectors++;
        assert(i<5 && loads==prior[i] && off==(i==3?0xacu:0x80u) && n==4 && value==targets[i]);
        if(i==2 && cut==BAD_RETURN)value=0x18001000;
        if(i==3) {
            switch(cut) {
            case NO_WRAPPER:(void)__real_osl_readl(aperture+0x2c/4);abort();
            case DIRECT_GEN2:off=0x70;break;
            case WRONG_WRAPPER:value=0x18101000;break;
            case SHORT_WRAPPER:n=2;break;
            case COMMAND_WRITE:off=4;value=0x406;break;
            default:break;
            }
        }
        if(i==4 && cut==NEXT_WINDOW)value=0x18001000;
    }
    __real_osl_pci_write_config(os,off,n,value);
    if(returning && selectors==4 && cut==REPEAT_WRAPPER) {
        __real_osl_pci_write_config(os,off,n,value);
        abort();
    }
}

static uint32_t return_load(volatile uint32_t *p,unsigned i) {
    assert(selectors==4 && i<4 && p==aperture+cc_offsets[i]/4);
    if(i==position) {
        unsigned total=0;
        unsigned long pa=0;
        switch(cut) {
        case CC_ADDRESS:(void)__real_osl_readl(aperture+cc_offsets[(i+1)%4]/4);abort();
        case CC_ALTER:*p^=1;break;
        case CC_WIDTH:(void)osl_readw((volatile uint16_t *)p);abort();
        case CC_WRITE:osl_writel(1,p);abort();
        case CC_DMA:(void)osl_dma_alloc_consistent(NULL,4096,12,&total,&pa);abort();
        case CC_EARLY:__real_osl_pci_write_config(NULL,0x80,4,0x18000000);abort();
        default:break;
        }
    }
    uint32_t value=__real_osl_readl(p);
    assert(value==cc_sample[i]);
    if(i==3 && cut==CC_EXTRA) { (void)__real_osl_readl(p);abort(); }
    if(i==3 && cut==CC_RETIRED)aperture[cc_offsets[position]/4]^=1;
    return value;
}

static void return_case(const struct limine_memmap_response *map) {
    injection=COMPLETE;
    if(cut==WRONG_CC)cc_sample[position]^=1;
    const struct pro112_stop_receipt *r=pro112_return_once(map,chip_sample,erom_sample,words,76,
        cut==NO_CC?NULL:cc_sample,cut==SHORT_CC?3:cut==LONG_CC?5:4);
    assert(r && !pro112_return_once(map,chip_sample,erom_sample,words,76,cc_sample,4));
    assert(!pro112_owner_once(map) && writes==1 && ep[0x80/4]==0x18001000 &&
           ep[0x70/4]==0x18101000 && ep[0xac/4]==0x20010);
    assert(r->expected_stop==(cut==RETURN_OK));
    if(cut<=WRONG_CC) {
        assert(!r->entered && !r->callbacks && !walks && !reads && !ecam && !loads && !selectors);
        assert(cut!=WRONG_CC || r->scrubbed);
        return;
    }
    assert(r->entered && r->interrupted && !r->timed_out && r->scrubbed && r->exit_unmapped && r->exit_stable);
    assert(r->rom_reads==87 && r->rom_words==76 && r->cfg_reads==14 && r->replies==2);
    assert(r->unexpected==(cut==CC_ALTER || cut==CC_RETIRED));
    assert(r->allocated==2008 && r->peak==2024 && !r->timers);
    assert(r->simulated_window==(cut==BAD_RETURN?0x1810a000u:0x18000000u));
    if(cut<REPEAT_WRAPPER) {
        assert(!r->wrapper_offset && !r->cc_reads && loads==89 && selectors==(cut==BAD_RETURN?3u:4u));
        return;
    }
    assert(r->wrapper_request==0xac && r->wrapper_offset==0x70 && r->simulated_wrapper==0x18100000);
    assert(r->pci_header==0x20010);
    unsigned count=cut==REPEAT_WRAPPER?0:cut<=CC_EARLY?position:4;
    assert(r->cc_reads==count && !memcmp(r->cc_values,cc_sample,count*4));
    assert(selectors==(cut>=CC_RETIRED?5u:4u));
    if(cut==RETURN_OK)assert(r->requests==5 && r->offset==0x80 && r->value==0x18000000 && r->callbacks==111);
}

static void return_faults(const struct limine_memmap_response *map) {
    unsigned cases=0;
    for(cut=NO_CC;cut<=RETURN_OK;cut++) {
        unsigned count=cut==WRONG_CC || (cut>=CC_ADDRESS && cut<=CC_EARLY) || cut==CC_RETIRED?4:1;
        for(position=0;position<count;position++) {
            pid_t pid=fork();
            assert(pid>=0);
            if(!pid) { return_case(map);_exit(0); }
            int status;
            assert(waitpid(pid,&status,0)==pid);
            if(!WIFEXITED(status) || WEXITSTATUS(status)) {
                fprintf(stderr,"ChipCommon return case %u position %u failed\n",cut,position);
                abort();
            }
            cases++;
        }
    }
    printf("PASS %u ChipCommon return faults and independent selector and reply order\n",cases-1);
}
