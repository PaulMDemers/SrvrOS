/* Separate private fault build. The normal replay does not wrap STA calls.
 * Independently count repeats per word instead of copying the owner's
 * ordered list. Every injection starts with a new owner in a child. */
extern uint32_t __real_osl_readl(volatile uint32_t *);
extern uint16_t osl_readw(volatile uint16_t *);
extern void osl_writel(uint32_t,volatile uint32_t *);
extern void osl_pci_write_config(void *,unsigned,unsigned,unsigned);
extern void *osl_dma_alloc_consistent(void *,unsigned,uint16_t,unsigned *,unsigned long *);

enum injection {
    BAD_WORD, BAD_ADDRESS, BAD_WIDTH, BAD_STORE, EARLY_RETURN, ROM_DMA,
    ALTER_READ, ALTER_RETIRED, WRONG_SELECTOR, PAST_END, COMPLETE
};
static enum injection injection;
static unsigned position,loads,index_word,repeated;
static volatile uint32_t *aperture;

static unsigned repetitions(unsigned index) {
    switch(index) {
    case 4:case 6:case 12:case 18:case 22:case 28:case 34:case 40:case 43:return 2;
    case 45:return 3;
    default:return 1;
    }
}

#include "test_pro112_owner_return.inc"

uint32_t __wrap_osl_readl(volatile uint32_t *p) {
    unsigned i=loads++;
    if(!i)aperture=p;
    if(i<2) {
        assert(p==aperture+(i?0xfc/4:0));
        uint32_t value=__real_osl_readl(p);
        assert(value==(i?erom_sample:chip_sample));
        return value;
    }
    if((chipstop || chipreply) && i==94)return chip_read(p);
    if(srom && i==93)return srom_load(p);
    if(returning && i>=89)return return_load(p,i-89);
    i-=2;
    assert(i<87 && index_word<76 && p==aperture+index_word);
    if(i==position) {
        unsigned total=0;
        unsigned long pa=0;
        switch(injection) {
        case BAD_ADDRESS:(void)__real_osl_readl(p+1);abort();
        case BAD_WIDTH:(void)osl_readw((volatile uint16_t *)p);abort();
        case BAD_STORE:osl_writel(1,p);abort();
        case EARLY_RETURN:osl_pci_write_config(NULL,0x80,4,0x18000000);abort();
        case ROM_DMA:(void)osl_dma_alloc_consistent(NULL,4096,12,&total,&pa);abort();
        case ALTER_READ:*p^=1;(void)__real_osl_readl(p);abort();
        default:break;
        }
    }
    uint32_t value=__real_osl_readl(p);
    assert(value==words[index_word]);
    if(++repeated==repetitions(index_word)) { index_word++;repeated=0; }
    if(i==86) {
        assert(index_word==76 && !repeated);
        if(injection==ALTER_RETIRED)aperture[0]^=1;
        if(injection==WRONG_SELECTOR) { osl_pci_write_config(NULL,0x70,4,0x18000000);abort(); }
        if(injection==PAST_END) { (void)__real_osl_readl(p+1);abort(); }
    }
    return value;
}

static void interrupt_once(const struct limine_memmap_response *map) {
    if(injection==BAD_WORD)words[position]^=1;
    const struct pro112_stop_receipt *r=pro112_erom_once(map,chip_sample,erom_sample,words,76);
    assert(r && r->scrubbed && !pro112_owner_once(map) && !pro112_chipcommon_once(map,chip_sample,erom_sample));
    assert(!pro112_erom_once(map,chip_sample,erom_sample,words,76) && writes==1);
    if(injection==BAD_WORD) {
        assert(!r->entered && !r->expected_stop && !r->callbacks && !walks && !reads && !ecam && !loads);
        return;
    }
    assert(r->entered && r->interrupted && !r->timed_out && r->exit_unmapped && r->exit_stable);
    assert(r->expected_stop==(injection==COMPLETE));
    assert(r->unexpected==(injection==ALTER_READ || injection==ALTER_RETIRED));
    assert(r->allocated==2008 && r->peak==2024 && !r->timers && r->replies==2);
    assert(r->simulated_window==0x1810a000 && r->cfg_reads==14);
    if(injection<=ALTER_READ) {
        assert(loads==3+position && r->rom_reads==position);
        assert(r->requests==(injection==EARLY_RETURN?3u:2u));
    } else {
        assert(loads==89 && r->rom_reads==87 && r->rom_words==76);
        assert(r->requests==(injection==PAST_END?2u:3u));
    }
}

static void rom_faults(const struct limine_memmap_response *map) {
    for(injection=BAD_WORD;injection<=COMPLETE;injection++) {
        unsigned count=injection==BAD_WORD?76:injection==BAD_ADDRESS?87:1;
        for(unsigned i=0;i<count;i++) {
            position=count>1?i:45;
            pid_t pid=fork();
            assert(pid>=0);
            if(!pid) { interrupt_once(map);_exit(0); }
            int status;
            assert(waitpid(pid,&status,0)==pid);
            if(!WIFEXITED(status) || WEXITSTATUS(status)) {
                fprintf(stderr,"EROM fault %u position %u failed\n",injection,position);
                abort();
            }
        }
    }
    puts("PASS 76 changed capture words, 87 address cuts, eight boundary faults and independent read order");
}
