/* Compare STA's requests to the captured D11 address descriptors before
 * injecting a fault. Only words 2, 3, 64 and 65 use capture evidence. */
extern uint8_t osl_readb(volatile uint8_t *);
enum d11_fault {
    DP_ROM, DP_SKIP_CHIP, DP_STALE_CHIP,
    DP_TARGET, DP_OFFSET, DP_LEGACY, DP_SHORT, DP_EARLY, DP_CONFIG, DP_STORE,
    DP_NEIGHBOR, DP_ALIAS, DP_WIDTH, DP_WRITE, DP_DMA, DP_EXTRA, DP_DIRTY,
    DP_CHANGED, DP_RETIRED, DP_REPEAT, DP_REWIND, DP_PRODUCT_INPUT, DP_VENDOR_INPUT, DP_SWAP,
    DP_SIGNATURE_INPUT, DP_REVISION_INPUT, DP_HEADER_SWAP,
    DP_OTHER_CRC, DP_NEXT_TARGET, DP_NEXT_OFFSET, DP_NEXT_SHORT, DP_NEXT_READ, DP_NEXT_CONFIG,
    DP_CC_ROM, DP_CC_WIDTH, DP_CC_STORE, DP_CC_DMA,
    DP_WRAP_TARGET, DP_WRAP_OFFSET, DP_WRAP_WIDTH, DP_WRAP_SECONDARY, DP_WRAP_REPEAT,
    DP_WRAP_READ, DP_WRAP_STORE, DP_WRAP_CONFIG, DP_WRAP_DMA, DP_WRAP_DIRTY,
    DP_ECHO_VALUE, DP_ECHO_TRACE, DP_ECHO_ADDRESS, DP_ECHO_ALIAS, DP_ECHO_WIDTH,
    DP_ECHO_READ, DP_ECHO_SELECTOR, DP_ECHO_CONFIG, DP_ECHO_DMA, DP_ECHO_DIRTY, DP_OK
};
static enum d11_fault dp_cut;
static unsigned accepted,target_bit;
static unsigned shadow_attempts,shadow_returned;
static unsigned cc_accepted,echo_attempts;
static bool protected_page,guard_checked;
extern bool __real_pro112_stop_attach(const struct sta_bus *,struct sta_result *);
extern void __real_osl_writel(uint32_t,volatile uint32_t *);
extern void osl_writeb(uint8_t,volatile uint8_t *);
static void d11_after_footer(void *os,unsigned off,unsigned n,unsigned value);

/* An equal-value store could escape a before/after byte comparison.
 * Keep the first private page inaccessible through the adapter unwind.
 * Restore access only for the owner's exit checks and scratch scrub. */
bool __wrap_pro112_stop_attach(const struct sta_bus *ops,struct sta_result *out) {
    bool interrupted=__real_pro112_stop_attach(ops,out);
    if(protected_page) {
        assert(interrupted && ops->regs==(volatile uint8_t *)aperture && !out->writes);
        assert(mprotect((void *)aperture,4096,PROT_READ|PROT_WRITE)==0);
        protected_page=false;
        guard_checked=true;
    }
    return interrupted;
}

static void cc_wrapper(void *os,unsigned off,unsigned n,unsigned value) {
    assert(chipwrite && selectors==30 && cc_accepted==1 && accepted==2);
    assert(off==0x70 && n==4 && words[6]==(value|0xc5u) && value==0x18100000);
    assert(shadow_returned==234 && !aperture[0x3800/4] && !aperture[0x39d0/4]);
    unsigned total=0;
    unsigned long pa=0;
    switch(dp_cut) {
    case DP_WRAP_TARGET:value^=1u<<position;break;
    case DP_WRAP_OFFSET:off=position?0x80:0xac;break;
    case DP_WRAP_WIDTH:n=position?1:2;break;
    case DP_WRAP_SECONDARY:value=words[7]&0xfffff000u;assert(value==0x18105000);break;
    case DP_WRAP_REPEAT:off=0x80;value=0x18000000;break;
    case DP_WRAP_READ:(void)__real_osl_readl(aperture+0x28/4);abort();
    case DP_WRAP_STORE:__real_osl_writel(0,aperture+0x28/4);abort();
    case DP_WRAP_CONFIG:(void)__real_osl_pci_read_config(os,0x70,4);abort();
    case DP_WRAP_DMA:(void)osl_dma_alloc_consistent(NULL,4096,12,&total,&pa);abort();
    case DP_WRAP_DIRTY:aperture[0x3800/4]=1;break;
    default:break;
    }
    __real_osl_pci_write_config(os,off,n,value);
    assert(dp_cut>=DP_ECHO_VALUE);
    cc_accepted++;
}

void __wrap_osl_writel(uint32_t value,volatile uint32_t *p) {
    if(chipwrite && cc_accepted==2) {
        assert(selectors==30 && !echo_attempts && p==aperture+0x28/4 && value==cc_sample[5]);
        echo_attempts++;
        unsigned total=0;
        unsigned long pa=0;
        switch(dp_cut) {
        case DP_ECHO_VALUE:value^=1u<<position;break;
        case DP_ECHO_TRACE:value=0x12340000;break;
        case DP_ECHO_ADDRESS:
            p=(volatile uint32_t *)((uintptr_t)p+(position==0?-4:position==1?4:2));break;
        case DP_ECHO_ALIAS:p=(volatile uint32_t *)((uintptr_t)p+(1ull<<32));break;
        case DP_ECHO_WIDTH:
            if(position)osl_writeb(0,(volatile uint8_t *)p);
            else osl_writew(0,(volatile uint16_t *)p);
            abort();
        case DP_ECHO_READ:(void)__real_osl_readl(p);abort();
        case DP_ECHO_SELECTOR:__real_osl_pci_write_config(NULL,0x80,4,0x18001000);abort();
        case DP_ECHO_CONFIG:(void)__real_osl_pci_read_config(NULL,0x80,4);abort();
        case DP_ECHO_DMA:(void)osl_dma_alloc_consistent(NULL,4096,12,&total,&pa);abort();
        case DP_ECHO_DIRTY:*p=1;break;
        default:
            assert(dp_cut==DP_OK && !protected_page && !guard_checked);
            assert(sysconf(_SC_PAGESIZE)==4096 && !((uintptr_t)aperture&4095));
            assert(mprotect((void *)aperture,4096,PROT_NONE)==0);
            protected_page=true;
            break;
        }
    }
    __real_osl_writel(value,p);
    abort(); /* No register store may return, including the expected echo. */
}

static void d11_select(void *os,unsigned off,unsigned n,unsigned value) {
    unsigned i=selectors++-26;
    if(i==2) { d11_after_footer(os,off,n,value);return; }
    if(i==3) { cc_wrapper(os,off,n,value);return; }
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
    if((dp_cut==DP_CHANGED || dp_cut==DP_OTHER_CRC) && i==position) {
        if(dp_cut==DP_OTHER_CRC)*p=empty_mac?0x430b:0xd50b;
        else *p^=1u<<target_bit;
        (void)__real_osl_readw(p);
        abort();
    }
    bool replace=i==position && ((dp_cut>=DP_NEIGHBOR && dp_cut<=DP_EXTRA) || dp_cut==DP_REPEAT);
    if(i<shadow_words && !replace) {
        uint16_t value=__real_osl_readw(p);
        assert(i<SHADOW_COUNT && value==expected_shadow(i));
        if(i==SIGNATURE_WORD)assert(value==signature_sample);
        if(i==REVISION_WORD)assert(value==revision_sample);
        if(i==3)assert(value==vendor_sample && ep[0]==0x43a014e4);
        if(i==2)assert(value==product_sample && ep[0x2c/4]==0x0134106b);
        shadow_returned++;
        if(dp_cut==DP_RETIRED && i==position)*p^=1u<<target_bit;
        return value;
    }
    assert(shadow_words!=SHADOW_COUNT || i<SHADOW_COUNT);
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

/* Only the ChipControl write-stop modes may return from request 29. */
static void d11_after_footer(void *os,unsigned off,unsigned n,unsigned value) {
    assert(shadow_words==SHADOW_COUNT && shadow_attempts==SHADOW_COUNT && shadow_returned==SHADOW_COUNT);
    assert(accepted==2 && selectors==29 && off==0x80 && n==4 && value==0x18000000);
    assert(words[3]==(value|0x05u));
    volatile uint16_t *next=(volatile uint16_t *)(aperture+0x3800/4)+SHADOW_COUNT;
    unsigned total=0;
    unsigned long pa=0;
    switch(dp_cut) {
    case DP_NEIGHBOR:(void)__real_osl_readw(next+1);break;
    case DP_ALIAS:(void)__real_osl_readw((volatile uint16_t *)((uintptr_t)next+(1ull<<32)));break;
    case DP_WIDTH:(void)osl_readb((volatile uint8_t *)next);break;
    case DP_WRITE:osl_writew(0,next);break;
    case DP_DMA:(void)osl_dma_alloc_consistent(NULL,4096,12,&total,&pa);break;
    case DP_EXTRA:__real_osl_pci_write_config(os,0x80,4,0x18001000);break;
    case DP_REPEAT:(void)__real_osl_readw(next-1);break;
    case DP_REWIND:(void)__real_osl_readw(next-2-position);break;
    case DP_NEXT_READ:(void)__real_osl_readw(next);break;
    case DP_NEXT_CONFIG:(void)__real_osl_pci_read_config(os,off,n);break;
    case DP_CC_STORE:__real_osl_writel(0,aperture+0x28/4);break;
    case DP_CC_DMA:(void)osl_dma_alloc_consistent(NULL,4096,12,&total,&pa);break;
    default:
        if(dp_cut==DP_DIRTY)next[1]=1;
        if(dp_cut==DP_NEXT_TARGET)value^=1u<<position;
        if(dp_cut==DP_NEXT_OFFSET)off=position?0x70:0xac;
        if(dp_cut==DP_NEXT_SHORT)n=2;
        if(dp_cut==DP_CC_WIDTH)n=1;
        __real_osl_pci_write_config(os,off,n,value);
        assert(chipwrite && dp_cut>=DP_WRAP_TARGET);
        cc_accepted++;
        return;
    }
    abort();
}

static void d11_case(const struct limine_memmap_response *map) {
    injection=COMPLETE;
    cut=RETURN_OK;
    pi_cut=PI_OK;
    sr_cut=SR_OK;
    ct_cut=dp_cut==DP_SKIP_CHIP?CT_NEXT:dp_cut==DP_STALE_CHIP?CT_RETIRED:CT_OK;
    if(dp_cut==DP_ROM)words[11+position]^=0x1000;
    if(dp_cut==DP_CC_ROM)words[position<32?3:6]^=1u<<(position%32);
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
    } else if(dp_cut==DP_SIGNATURE_INPUT) {
        static const uint16_t wrong[]={0,0xffff,0x3406,0x5372};
        signature_sample=position<16?signature_sample^(1u<<position):wrong[position-16];
    } else if(dp_cut==DP_REVISION_INPUT) {
        static const uint16_t wrong[]={0,0xffff,0x2024,0x0634};
        revision_sample=position<16?revision_sample^(1u<<position):wrong[position-16];
    } else if(dp_cut==DP_HEADER_SWAP) {
        uint16_t saved=signature_sample;
        signature_sample=revision_sample;
        revision_sample=saved;
    }
    const struct pro112_stop_receipt *r=shadow_case(map,chip_sample,erom_sample,shadow_words,product,vendor);
    assert(r);
    assert(!protected_page && guard_checked==(chipwrite && dp_cut==DP_OK));
    check_shadow_retries(map,chip_sample,erom_sample);
    assert(!pro112_owner_once(map) && !pro112_after_chipcontrol_once(map,chip_sample,erom_sample,
                                                                   words,76,cc_sample,6,pi_sample));
    assert(writes==1 && ep[0x80/4]==0x18001000 && ep[0x70/4]==0x18101000 && ep[0xac/4]==0x20010);
    if(dp_cut>=DP_PRODUCT_INPUT && dp_cut<=DP_HEADER_SWAP) {
        assert(!r->entered && !r->expected_stop && !r->callbacks && !r->shadow_reads);
        assert(!walks && !reads && !ecam && !selectors && !loads);
        return;
    }
    assert(r->scrubbed && r->expected_stop==(dp_cut==DP_OK));
    if(dp_cut==DP_ROM || dp_cut==DP_CC_ROM) {
        assert(!r->entered && !walks && !reads && !ecam && !selectors && !loads);
        return;
    }
    assert(r->entered && r->interrupted && !r->timed_out && r->exit_stable && r->exit_unmapped);
    assert(r->unexpected==(dp_cut==DP_STALE_CHIP || dp_cut==DP_DIRTY || dp_cut==DP_OTHER_CRC ||
                           dp_cut==DP_CHANGED || dp_cut==DP_RETIRED ||
                           dp_cut==DP_WRAP_DIRTY || dp_cut==DP_ECHO_DIRTY));
    assert(r->allocated==3088 && r->peak==7264 && !r->timers);
    assert(chip_returned==(dp_cut!=DP_SKIP_CHIP) && r->chipcontrol_reads==(unsigned)chip_returned);
    assert(r->completed_reads==95u+chip_returned+shadow_returned && r->core_steps==22+accepted+cc_accepted);
    assert(accepted==(dp_cut<DP_TARGET?0u:dp_cut<=DP_STORE?position:2u));
    assert(cc_accepted==(!chipwrite || dp_cut<DP_WRAP_TARGET?0u:dp_cut<DP_ECHO_VALUE?1u:2u));
    assert(echo_attempts==(cc_accepted==2));
    assert(r->simulated_window==(accepted && !cc_accepted?0x18001000u:0x18000000u));
    assert(r->simulated_wrapper==(accepted==2 && cc_accepted<2?0x18101000u:0x18100000u));
    if(cc_accepted<2)assert(!r->denied_write_width);
    if(dp_cut==DP_ECHO_VALUE || dp_cut==DP_ECHO_TRACE)
        assert(r->denied_write_width==4 && r->denied_write_value==(dp_cut==DP_ECHO_TRACE?0x12340000:1u<<position));
    if(dp_cut==DP_ECHO_WIDTH)assert(r->denied_write_width==(position?1u:2u));
    if(dp_cut==DP_ECHO_ALIAS || dp_cut==DP_ECHO_ADDRESS || dp_cut==DP_ECHO_READ)assert(!r->denied_write_width);
    bool full=shadow_returned==SHADOW_COUNT;
    assert(shadow_attempts==(accepted==2?shadow_returned+!full:0u));
    if(full)assert(selectors==(cc_accepted?30u:29u));
    if((dp_cut>=DP_NEIGHBOR && dp_cut<=DP_EXTRA) || dp_cut==DP_CHANGED || dp_cut==DP_OTHER_CRC || dp_cut==DP_REPEAT)
        assert(shadow_returned==position);
    else if(accepted==2)assert(shadow_returned==shadow_words);
    check_shadow_receipt(r,shadow_returned);
    assert(r->shadow_request_width==(!full && (dp_cut==DP_OK || dp_cut==DP_DIRTY || dp_cut==DP_RETIRED)?2u:0u));
    if(dp_cut==DP_OK) {
        assert(shadow_returned==shadow_words);
        if(chipwrite) {
            check_footer(r);
            check_chip_write(r);
        } else if(full) {
            check_footer(r);
            assert(r->requests==29 && r->offset==0x80 && r->value==0x18000000);
            assert(r->refused==1 && r->detail==0x80);
        } else {
            assert(r->requests==28 && r->offset==0x70 && r->value==0x18101000);
            assert(r->refused==2 && r->detail==0x3800+2*shadow_words);
        }
        assert(r->callbacks==147+shadow_words+full+chipwrite && r->cfg_reads==24);
    }
}

static void d11_faults(const struct limine_memmap_response *map) {
    unsigned cases=0;
    /* Count only successful isolated checks. Each new word must see both
     * 16-bit mutation sweeps, all six request faults and a repeated read. */
    unsigned changed[SHADOW_COUNT]={0},retired[SHADOW_COUNT]={0};
    unsigned denied[SHADOW_COUNT+1]={0};
    unsigned primary=0,wrapper=0,echo=0;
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
        else if(dp_cut==DP_SIGNATURE_INPUT || dp_cut==DP_REVISION_INPUT)count=shadow_words>=MAC_WORD?20:0;
        else if(dp_cut==DP_HEADER_SWAP)count=shadow_words>=MAC_WORD;
        else if(dp_cut>=DP_OTHER_CRC && dp_cut<=DP_NEXT_CONFIG)
            count=shadow_words!=SHADOW_COUNT?0:dp_cut==DP_NEXT_TARGET?32:dp_cut==DP_NEXT_OFFSET?2:1;
        else if(dp_cut>=DP_CC_ROM && dp_cut<DP_OK) {
            if(!chipwrite)count=0;
            else if(dp_cut==DP_CC_ROM)count=64;
            else if(dp_cut==DP_WRAP_TARGET || dp_cut==DP_ECHO_VALUE)count=32;
            else if(dp_cut==DP_WRAP_OFFSET || dp_cut==DP_WRAP_WIDTH || dp_cut==DP_ECHO_WIDTH)count=2;
            else if(dp_cut==DP_ECHO_ADDRESS)count=3;
        }
        for(unsigned i=0;i<count;i++) {
            position=i;
            if(dp_cut==DP_OTHER_CRC)position=FOOTER_WORD;
            if(dp_cut==DP_TARGET) { position=i%2;target_bit=i/2; }
            if(dp_cut==DP_CHANGED || dp_cut==DP_RETIRED) { position=i/16;target_bit=i%16; }
            if(dp_cut==DP_REPEAT)position=i+1;
            pid_t pid=fork();
            assert(pid>=0);
            if(!pid) { d11_case(map);_exit(0); }
            int status;
            assert(waitpid(pid,&status,0)==pid);
            if(!WIFEXITED(status) || WEXITSTATUS(status)) {
                fprintf(stderr,"D11 pair case %u variation %u position %u failed\n",dp_cut,i,position);
                abort();
            }
            if(dp_cut==DP_CHANGED)changed[position]|=1u<<target_bit;
            if(dp_cut==DP_RETIRED)retired[position]|=1u<<target_bit;
            if(dp_cut>=DP_NEIGHBOR && dp_cut<=DP_EXTRA)denied[position]|=1u<<(dp_cut-DP_NEIGHBOR);
            if(dp_cut==DP_REPEAT)denied[position]|=1u<<6;
            if(dp_cut==DP_NEXT_TARGET)primary|=1u<<position;
            if(dp_cut==DP_WRAP_TARGET)wrapper|=1u<<position;
            if(dp_cut==DP_ECHO_VALUE)echo|=1u<<position;
            cases++;
        }
    }
    if(shadow_words>=SIGNATURE_WORD) {
        unsigned first=shadow_words==SIGNATURE_WORD?FIRST_BATCH_WORD:
                       shadow_words==MAC_WORD?SIGNATURE_WORD:shadow_words==FOOTER_WORD?MAC_WORD:FOOTER_WORD;
        for(unsigned i=first;i<shadow_words;i++) {
            assert(changed[i]==0xffff && retired[i]==0xffff && denied[i]==0x7f);
            printf("PASS word %u +%04x mutations=%04x/%04x denials=%02x%s\n",
                   i,0x3800+2*i,changed[i],retired[i],denied[i],
                   shadow_words<FOOTER_WORD?"":empty_mac?" MAC=empty":" MAC=synthetic");
        }
        assert(denied[shadow_words]==0x7f);
        if(chipwrite) {
            assert(primary==UINT32_MAX && wrapper==UINT32_MAX && echo==UINT32_MAX);
            for(unsigned i=0;i<shadow_words;i++)
                assert(changed[i]==0xffff && retired[i]==0xffff && denied[i]==(i?0x7f:0x3f));
            printf("PASS %u D11 pair faults and %s ChipControl write refusal, 29=%08x 30=%08x echo=%08x PROT_NONE\n",
                   cases-1,empty_mac?"empty":"synthetic",primary,wrapper,echo);
        } else if(shadow_words==SHADOW_COUNT)
            printf("PASS %u D11 pair faults and %s footer before selector 29 refusal\n",cases-1,empty_mac?"empty":"synthetic");
        else if(shadow_words==FOOTER_WORD)
            printf("PASS %u D11 pair faults and %s MAC before footer refusal\n",cases-1,empty_mac?"empty":"synthetic");
        else if(shadow_words==MAC_WORD)
            printf("PASS %u D11 pair faults and R11 words 64-71 before station address refusal\n",cases-1);
        else printf("PASS %u D11 pair faults and synthetic words 25-63 before signature refusal\n",cases-1);
    } else if(shadow_words>=5)
        printf("PASS %u D11 pair faults and synthetic word %u before word %u refusal\n",
               cases-1,shadow_words-1,shadow_words);
    else printf("PASS %u D11 pair faults and %s\n",cases-1,
           shadow_words==4?"captured vendor before word 4 refusal":
           shadow_words==3?"captured product before vendor read refusal":
           shadow_words==2?"two synthetic shadow replies before third read refusal":shadow_words?
           "one synthetic shadow reply before second read refusal":"first shadow read refusal without a reply");
}
