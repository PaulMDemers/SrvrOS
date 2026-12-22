/* Compare STA's requests to the captured D11 address descriptors before
 * injecting a fault. Shadow words 0, 1, 4 and 5 are synthetic. */
extern uint8_t osl_readb(volatile uint8_t *);
enum d11_fault {
    DP_ROM, DP_SKIP_CHIP, DP_STALE_CHIP,
    DP_TARGET, DP_OFFSET, DP_LEGACY, DP_SHORT, DP_EARLY, DP_CONFIG, DP_STORE,
    DP_NEIGHBOR, DP_ALIAS, DP_WIDTH, DP_WRITE, DP_DMA, DP_EXTRA, DP_DIRTY,
    DP_CHANGED, DP_RETIRED, DP_REPEAT, DP_REWIND, DP_PRODUCT_INPUT, DP_VENDOR_INPUT, DP_SWAP, DP_OK
};
static enum d11_fault dp_cut;
static unsigned accepted,target_bit;
static unsigned shadow_attempts,shadow_returned;

static void d11_select(void *os,unsigned off,unsigned n,unsigned value) {
    unsigned i=selectors++-26;
    assert(i<2 && accepted==i && chip_returned && loads==95 && halfwords==1 && caps==10);
    assert(n==4 && off==(i?0x70u:0x80u));
    assert((words[11+i]&0xfffu)==(i?0xc5u:0x05u) && value==(words[11+i]&0xfffff000u));
    if(i==position) {
        switch(dp_cut) {
        case DP_TARGET:value^=1u<<target_bit;break;
        case DP_OFFSET:off=i?0x80:0x70;break;
        case DP_LEGACY:off=0xac;break;
        case DP_SHORT:n=2;break;
        case DP_EARLY:(void)__real_osl_readw((volatile uint16_t *)(aperture+0x3800/4));abort();
        case DP_CONFIG:(void)__real_osl_pci_read_config(os,0x80,4);abort();
        case DP_STORE:osl_writel(0,aperture+0x28/4);abort();
        default:break;
        }
    }
    __real_osl_pci_write_config(os,off,n,value);
    accepted++;
}

static uint16_t d11_shadow_request(volatile uint16_t *p) {
    assert(accepted==2 && selectors==28 && chip_returned && loads==95 && halfwords==1 && caps==10);
    unsigned i=shadow_attempts++;
    assert(i==shadow_returned && i<=shadow_words && (uintptr_t)p==(uintptr_t)aperture+0x3800+2*i);
    if(dp_cut==DP_CHANGED && i==position) {
        *p^=1u<<target_bit;
        (void)__real_osl_readw(p);
        abort();
    }
    bool replace=i==position && ((dp_cut>=DP_NEIGHBOR && dp_cut<=DP_EXTRA) || dp_cut==DP_REPEAT);
    if(i<shadow_words && !replace) {
        uint16_t value=__real_osl_readw(p);
        static const uint16_t expected[]={0x0001,0x0000,0x0112,0x106b,0x0000,0x0000};
        assert(value==expected[i]);
        if(i==3)assert(value==vendor_sample && ep[0]==0x43a014e4);
        if(i==2)assert(value==product_sample && ep[0x2c/4]==0x0134106b);
        shadow_returned++;
        if(dp_cut==DP_RETIRED && i==position)*p^=1u<<target_bit;
        return value;
    }
    unsigned total=0;
    unsigned long pa=0;
    switch(dp_cut) {
    case DP_NEIGHBOR:(void)__real_osl_readw(p+1);break;
    case DP_ALIAS:(void)__real_osl_readw((volatile uint16_t *)((uintptr_t)p+(1ull<<32)));break;
    case DP_WIDTH:
        if(i)(void)osl_readb((volatile uint8_t *)p);
        else (void)__real_osl_readl(aperture+0x3800/4);
        break;
    case DP_WRITE:osl_writew(0,p);break;
    case DP_DMA:(void)osl_dma_alloc_consistent(NULL,4096,12,&total,&pa);break;
    case DP_EXTRA:__real_osl_pci_write_config(NULL,0x80,4,0x18000000);break;
    case DP_DIRTY:p[1]=1;(void)__real_osl_readw(p);break;
    case DP_REPEAT:(void)__real_osl_readw(p-1);break;
    case DP_REWIND:(void)__real_osl_readw(p-2-position);break;
    case DP_RETIRED:
    case DP_OK:(void)__real_osl_readw(p);break;
    default:break;
    }
    abort(); /* Even a zero return would be a failure. */
}

static void d11_case(const struct limine_memmap_response *map) {
    injection=COMPLETE;
    cut=RETURN_OK;
    pi_cut=PI_OK;
    sr_cut=SR_OK;
    ct_cut=dp_cut==DP_SKIP_CHIP?CT_NEXT:dp_cut==DP_STALE_CHIP?CT_RETIRED:CT_OK;
    if(dp_cut==DP_ROM)words[11+position]^=0x1000;
    uint16_t product=product_sample,vendor=vendor_sample;
    if(dp_cut==DP_PRODUCT_INPUT) {
        static const uint16_t wrong[]={0x0134,0,0xffff,0x1201};
        product=position<16?product^(1u<<position):wrong[position-16];
    } else if(dp_cut==DP_VENDOR_INPUT) {
        static const uint16_t wrong[]={0x14e4,0,0xffff,0x6b10,0x0112};
        vendor=position<16?vendor^(1u<<position):wrong[position-16];
    } else if(dp_cut==DP_SWAP) {
        product=vendor_sample;
        vendor=product_sample;
    }
    const struct pro112_stop_receipt *r=shadow_words==6?
        pro112_synthetic_word5_once(map,chip_sample,erom_sample,words,76,cc_sample,6,pi_sample,product,vendor):
        shadow_words==5?
        pro112_synthetic_word4_once(map,chip_sample,erom_sample,words,76,cc_sample,6,pi_sample,product,vendor):
        shadow_words==4?
        pro112_shadow_vendor_once(map,chip_sample,erom_sample,words,76,cc_sample,6,pi_sample,product,vendor):
        shadow_words==3?
        pro112_shadow_product_once(map,chip_sample,erom_sample,words,76,cc_sample,6,pi_sample,product):
        shadow_words==2?
        pro112_synthetic_shadow_pair_once(map,chip_sample,erom_sample,words,76,cc_sample,6,pi_sample):
        shadow_words==1?
        pro112_synthetic_shadow_once(map,chip_sample,erom_sample,words,76,cc_sample,6,pi_sample):
        pro112_d11_pair_once(map,chip_sample,erom_sample,words,76,cc_sample,6,pi_sample);
    assert(r && !pro112_d11_pair_once(map,chip_sample,erom_sample,words,76,cc_sample,6,pi_sample));
    assert(!pro112_synthetic_shadow_once(map,chip_sample,erom_sample,words,76,cc_sample,6,pi_sample));
    assert(!pro112_synthetic_shadow_pair_once(map,chip_sample,erom_sample,words,76,cc_sample,6,pi_sample));
    assert(!pro112_synthetic_word5_once(map,chip_sample,erom_sample,words,76,cc_sample,6,
                                        pi_sample,product_sample,vendor_sample));
    assert(!pro112_synthetic_word4_once(map,chip_sample,erom_sample,words,76,cc_sample,6,
                                        pi_sample,product_sample,vendor_sample));
    assert(!pro112_shadow_vendor_once(map,chip_sample,erom_sample,words,76,cc_sample,6,
                                      pi_sample,product_sample,vendor_sample));
    assert(!pro112_shadow_product_once(map,chip_sample,erom_sample,words,76,cc_sample,6,pi_sample,product_sample));
    assert(!pro112_owner_once(map) && !pro112_after_chipcontrol_once(map,chip_sample,erom_sample,
                                                                   words,76,cc_sample,6,pi_sample));
    assert(writes==1 && ep[0x80/4]==0x18001000 && ep[0x70/4]==0x18101000 && ep[0xac/4]==0x20010);
    if(dp_cut==DP_PRODUCT_INPUT || dp_cut==DP_VENDOR_INPUT || dp_cut==DP_SWAP) {
        assert(!r->entered && !r->expected_stop && !r->callbacks && !r->shadow_reads);
        assert(!walks && !reads && !ecam && !selectors && !loads);
        return;
    }
    assert(r->scrubbed && r->expected_stop==(dp_cut==DP_OK));
    if(dp_cut==DP_ROM) {
        assert(!r->entered && !walks && !reads && !ecam && !selectors && !loads);
        return;
    }
    assert(r->entered && r->interrupted && !r->timed_out && r->exit_stable && r->exit_unmapped);
    assert(r->unexpected==(dp_cut==DP_STALE_CHIP || dp_cut==DP_DIRTY ||
                           dp_cut==DP_CHANGED || dp_cut==DP_RETIRED));
    assert(r->allocated==3088 && r->peak==7264 && !r->timers);
    assert(chip_returned==(dp_cut!=DP_SKIP_CHIP) && r->chipcontrol_reads==(unsigned)chip_returned);
    assert(r->completed_reads==95u+chip_returned+shadow_returned && r->core_steps==22+accepted);
    assert(accepted==(dp_cut<DP_TARGET?0u:dp_cut<=DP_STORE?position:2u));
    assert(r->simulated_window==(accepted?0x18001000u:0x18000000u));
    assert(r->simulated_wrapper==(accepted==2?0x18101000u:0x18100000u));
    assert(shadow_attempts==(accepted==2?1u+shadow_returned:0u));
    if((dp_cut>=DP_NEIGHBOR && dp_cut<=DP_EXTRA) || dp_cut==DP_CHANGED || dp_cut==DP_REPEAT)
        assert(shadow_returned==position);
    else if(accepted==2)assert(shadow_returned==shadow_words);
    assert(r->shadow_reads==shadow_returned);
    assert(r->shadow_words[0]==(shadow_returned?0x0001u:0u));
    assert(r->shadow_words[1]==0x0000);
    assert(r->shadow_words[2]==(shadow_returned>=3?0x0112u:0u));
    assert(r->shadow_words[3]==(shadow_returned>=4?0x106bu:0u));
    assert(r->shadow_words[4]==0x0000 && r->shadow_words[5]==0x0000);
    assert(r->shadow_request_width==(dp_cut==DP_OK || dp_cut==DP_DIRTY || dp_cut==DP_RETIRED?2u:0u));
    if(dp_cut==DP_OK) {
        assert(shadow_returned==shadow_words);
        assert(r->requests==28 && r->offset==0x70 && r->value==0x18101000);
        assert(r->refused==2 && r->detail==0x3800+2*shadow_words);
        assert(r->callbacks==147+shadow_words && r->cfg_reads==24);
    }
}

static void d11_faults(const struct limine_memmap_response *map) {
    unsigned cases=0;
    for(dp_cut=DP_ROM;dp_cut<=DP_OK;dp_cut++) {
        unsigned count=1;
        if(dp_cut==DP_TARGET)count=64; /* Every bit of each selector value. */
        else if(dp_cut==DP_ROM || (dp_cut>=DP_OFFSET && dp_cut<=DP_STORE))count=2;
        else if(dp_cut>=DP_NEIGHBOR && dp_cut<=DP_EXTRA)count=shadow_words+1;
        else if(dp_cut==DP_CHANGED || dp_cut==DP_RETIRED)count=16*shadow_words;
        else if(dp_cut==DP_REPEAT)count=shadow_words;
        else if(dp_cut==DP_REWIND)count=shadow_words>1?shadow_words-1:0;
        else if(dp_cut==DP_PRODUCT_INPUT)count=shadow_words>=3?20:0;
        else if(dp_cut==DP_VENDOR_INPUT)count=shadow_words>=4?21:0;
        else if(dp_cut==DP_SWAP)count=shadow_words>=4;
        for(unsigned i=0;i<count;i++) {
            position=i;
            if(dp_cut==DP_TARGET) { position=i%2;target_bit=i/2; }
            if(dp_cut==DP_CHANGED || dp_cut==DP_RETIRED) { position=i/16;target_bit=i%16; }
            if(dp_cut==DP_REPEAT)position=i+1;
            pid_t pid=fork();
            assert(pid>=0);
            if(!pid) { d11_case(map);_exit(0); }
            int status;
            assert(waitpid(pid,&status,0)==pid);
            if(!WIFEXITED(status) || WEXITSTATUS(status)) {
                fprintf(stderr,"D11 pair case %u variation %u failed\n",dp_cut,i);
                abort();
            }
            cases++;
        }
    }
    printf("PASS %u D11 pair faults and %s\n",cases-1,
           shadow_words==6?"synthetic word 5 before word 6 refusal":
           shadow_words==5?"synthetic word 4 before word 5 refusal":
           shadow_words==4?"captured vendor before word 4 refusal":
           shadow_words==3?"captured product before vendor read refusal":
           shadow_words==2?"two synthetic shadow replies before third read refusal":shadow_words?
           "one synthetic shadow reply before second read refusal":"first shadow read refusal without a reply");
}
