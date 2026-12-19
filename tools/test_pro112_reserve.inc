/* PMM host harness. Guard words surround the entire pitched buffer. */
static uint64_t pattern_fixture[PATTERN_WORDS+2];
static unsigned mapping_failure;
uint64_t vmm_kernel_address_space(void) { return 0x1000; }
bool vmm_kernel_dma_alias(uint64_t root,uint64_t va,uint64_t pa,uint32_t pages,
                          unsigned bits,struct vmm_alias_observation *out) {
    assert(!irq_enabled && root==0x1000 && bits==39 && va==hhdm+pa);
    assert(pa>=0x800000 && !((pa-0x800000)%0x1000000));
    unsigned offset=(pa-0x800000)/4096;
    assert(offset<DISPLAY_FRAMES && pages==(DISPLAY_FRAMES-offset>4096 ? 4096 : DISPLAY_FRAMES-offset));
    out->pat_index=mapping_failure==2;
    return !(mapping_failure==1 && offset+pages==DISPLAY_FRAMES);
}
static void reject_display_free(uint64_t base,uint64_t count) {
    expect_halt=true;
    if (!setjmp(trap)) {
        pmm_free_frame_range(base,count);
        abort();
    }
    expect_halt=false;
    irq_restore(1);
}
static void test_display_reservation(void) {
    reset();
    const uint64_t base=0x800000, first=base/4096, last=first+DISPLAY_FRAMES-1;
    uint64_t before=free_count;
    struct display_ticket lease={0}, second={0};
    assert(!display_claim(0,&lease) && !display_claim(base+4096,&lease));
    assert(!display_claim(UINT64_MAX-0x1fffff,&lease));
    assert(!display_claim(0x8000000,&lease));
    /* A late conflict may not reserve even the first frame. */
    bitmap_set(last,true);set_frame_tag(last,PMM_FRAME_DMA);
    assert(!display_claim(base,&lease) && !display_hold.base && free_count==before-1);
    assert(!bitmap_get(first) && tags[first]==PMM_FRAME_FREE);
    bitmap_set(last,false);set_frame_tag(last,PMM_FRAME_FREE);
    assert(display_claim(base,&lease));
    assert(!display_claim(base,&second) && !display_claim(0x2800000,&second));
    assert(!pmm_pin_boot_dma(base,base+4096));
    assert(!bitmap_get(first-1) && !bitmap_get(last+1));
    assert(pmm_alloc_frames_above_tagged(2,base,PMM_FRAME_DMA)==(last+1)*4096);
    assert(pmm_alloc_frames_above(1,base-4096)==base-4096);
    reject_display_free(base-4096,2);
    reject_display_free(last*4096,1);
    assert(tags[first-1]==PMM_FRAME_GENERAL && display_span(base,PMM_FRAME_RESERVED));
    assert(!display_release((struct display_ticket){base+4096,lease.generation}));
    tags[last]=PMM_FRAME_DMA;
    assert(!display_release(lease) && bitmap_get(first));
    tags[last]=PMM_FRAME_RESERVED;
    assert(display_release(lease) && !display_release(lease));
    assert(display_claim(base,&second) && !display_release(lease));
    assert(display_release(second));
    assert(pmm_alloc_frames_above(2,base)==base);
    reset();
    const uint64_t guard=0xaabbccdd11223344ull;
    uint64_t *data=pattern_fixture+1;
    hhdm=(uint64_t)data-base;
    pattern_fixture[0]=pattern_fixture[PATTERN_WORDS+1]=guard;
    data[0]=data[PATTERN_WORDS-1]=guard;
    for (mapping_failure=1;mapping_failure<=2;mapping_failure++) {
        assert(pro112_reservation_trial(base) && failed_sample && !pattern_written);
        assert(pro112_hold_finish(false) && free_count==before);
        assert(data[0]==guard && data[PATTERN_WORDS-1]==guard);
    }
    mapping_failure=0;
    irq_enabled=false;
    assert(pro112_reservation_trial(base) && !irq_enabled && !latency_depth);
    assert(display_intact() && free_count==before-DISPLAY_FRAMES);
    pro112_hold_check(true);
    assert(samples==1 && !enabled_samples && !irq_enabled);
    assert(pro112_hold_finish(false) && !irq_enabled && !display_hold.base);
    irq_enabled=true;
    assert(pro112_reservation_trial(base) && irq_enabled && !latency_depth);
    pro112_hold_check(false);
    assert(display_intact() && !samples);
    for (unsigned n=1;n<=64;n++) {
        uint64_t addr=pmm_alloc_frames_above_tagged(n,base,PMM_FRAME_DMA);
        assert(addr>last*4096 && irq_enabled);
        pro112_hold_check(true);
        assert(display_intact() && !failed_sample && irq_enabled && !latency_depth);
    }
    assert(samples==64 && enabled_samples==64 && !failed_sample);
    assert(pattern_compare(data,false)==PATTERN_WORDS);
    assert(data[1440]==pattern_word(1440) && data[PATTERN_WORDS-1]==pattern_word(PATTERN_WORDS-1));
    uint64_t at_exit=free_count;
    assert(pro112_hold_finish(true) && free_count==at_exit+DISPLAY_FRAMES);
    assert(display_span(base,PMM_FRAME_FREE) && !display_hold.base);
    assert(pattern_compare(data,true)==PATTERN_WORDS && !pattern_written);
    assert(pro112_hold_finish(false) && free_count==at_exit+DISPLAY_FRAMES);
    pro112_hold_check(true);
    assert(samples==64 && irq_enabled);
    reset();
    assert(pro112_reservation_trial(base));
    tags[last]=PMM_FRAME_DMA;
    pro112_hold_check(true);
    assert(failed_sample && !pro112_hold_finish(true));
    assert(bitmap_get(first) && display_hold.base==base && irq_enabled);
    tags[last]=PMM_FRAME_RESERVED;
    assert(pro112_hold_finish(false) && free_count==before && !display_hold.base);
    assert(pro112_reservation_trial(base) && !failed_sample && !samples);
    assert(pro112_hold_finish(false) && display_span(base,PMM_FRAME_FREE));
    assert(pro112_reservation_trial(base));
    unsigned offsets[]={0,1440,PATTERN_WORDS/2,PATTERN_WORDS-1};
    for (unsigned i=0;i<4;i++) {
        data[offsets[i]]^=1;
        assert(pattern_compare(data,false)==offsets[i]);
        pro112_hold_check(true);
        assert(failed_sample);
        data[offsets[i]]^=1;
    }
    mapping_failure=1;
    assert(!pro112_hold_finish(true) && display_hold.base==base && pattern_written);
    mapping_failure=0;
    assert(pro112_hold_finish(true) && failed_sample && !pattern_written);
    assert(pattern_compare(data,true)==PATTERN_WORDS && free_count==before);
    assert(pattern_fixture[0]==guard && pattern_fixture[PATTERN_WORDS+1]==guard);
#if defined(SRVROS_PRO112_PAIR) || defined(SRVROS_PRO112_DUAL)
    assert(pro112_reservation_trial(base) && !pro112_shadow_memory() && !shadow_mode);
    data[PATTERN_WORDS-1]^=1;
    pro112_hold_check(true);
    assert(failed_sample && pattern_compare(data,false)==PATTERN_WORDS-1);
    assert(pro112_hold_finish(false) && pattern_compare(data,true)==PATTERN_WORDS);
#else
    assert(pro112_reservation_trial(base) && pro112_shadow_memory()==data);
    data[0]=0;
    data[1439]=0;
    data[PATTERN_WORDS-33]=0;
    pro112_hold_check(true);
    assert(!failed_sample && check_padding(data)==57600);
    data[1440]^=1;
    pro112_hold_check(true);
    assert(failed_sample && !check_padding(data));
    data[1440]^=1;
    data[PATTERN_WORDS-1]^=1;
    assert(check_padding(data)==57599);
    assert(pro112_hold_finish(true) && pattern_compare(data,true)==PATTERN_WORDS);
#endif
    assert(!pro112_shadow_memory() && free_count==before);
#ifdef SRVROS_PRO112_REHEARSE
    assert(pro112_reservation_trial(base));
#if defined(SRVROS_PRO112_FLIP) && !defined(SRVROS_PRO112_MOTION)
    /* Independently address every pixel through the forward X tile formula. */
    for (unsigned y=0;y<1800;y++) for (unsigned x=0;x<2944;x++) {
        unsigned off=(y&~7u)*2944+(x&~127u)*8+(y&7)*128+(x&127);
        assert(off<2*PATTERN_WORDS);
        uint32_t pixel=(uint32_t)(data[off/2]>>(32*(off%2)));
        assert(pixel==(x>=2880 ? 0 : card_pixel112(x,y)));
    }
    for (unsigned y=112;y<548;y++)
        for (unsigned x=112;x<2768;x++) assert(card_pixel112(x,y)==0x071629);
    assert(card_pixel112(2879,1799)==0xffffff && card_pixel112(180,1180)==0xff414b);
#endif
    assert(!pro112_pin_flush(base,desktop_ticket.generation+1));
    data[PATTERN_WORDS-1]^=1;
    assert(!pro112_pin_flush(base,desktop_ticket.generation) && !retain112);
    data[PATTERN_WORDS-1]^=1;
    data[1]^=1;
    assert(!pro112_pin_flush(base,desktop_ticket.generation));
    data[1]^=1;
    assert(pro112_pin_flush(base,desktop_ticket.generation));
    assert(!pro112_pin_flush(base,desktop_ticket.generation));
#ifdef SRVROS_PRO112_MOTION
    uint64_t ticket=desktop_ticket.generation;
    assert(!pro112_motion_draw(base,ticket+1,0,0) && !pro112_motion_draw(base,ticket,1,1));
    mapping_failure=1;
    assert(!pro112_motion_draw(base,ticket,0,0));
    mapping_failure=0;
    for (unsigned n=0;n<300;n++) {
        assert(!pro112_motion_draw(base,ticket,n,1-n%2));
        assert(pro112_motion_draw(base,ticket,n,n%2));
        assert(!pro112_motion_draw(base,ticket,n,n%2));
#ifdef SRVROS_PRO112_COMPOSITE
        c112_check_full(data+(n&1)*M112_WORDS);
#else
        /* Independent forward X-tile walk across both surfaces, including
         * previous bar locations, turnarounds and invisible padding. */
        for (unsigned b=0;b<2;b++) {
            unsigned frame=b==n%2 ? n : n-1;
#if defined(SRVROS_PRO112_STARTUP) && !defined(SRVROS_PRO112_IMMEDIATE)
            if (n==1 && !b) assert(!memcmp(data,data+M112_WORDS,M112_WORDS*8));
            unsigned phase=(frame && frame<300 ? frame-1 : frame)%150;
#else
            unsigned phase=frame%150;
#endif
            unsigned left=176+32*(phase>75 ? 150-phase : phase);
            for (unsigned y=96;y<1704;y+=107) for (unsigned x=0;x<2944;x+=2) {
                unsigned off=(y&~7u)*2944+(x&~127u)*8+(y&7)*128+(x&127);
                unsigned dx=x-left;
                uint32_t want=x>=2880 ? 0 : x<16 || x>=2864 ? 0xffffff :
                    frame>=300 || dx>=128 ? 0x071629 : dx<16 || dx>=112 ? 0xffffff : 0xff741c;
                assert(data[b*M112_WORDS+off/2]==want*0x100000001ull);
            }
        }
#endif
    }
    assert(!pro112_motion_draw(base,ticket,300,0) && pattern_compare(data,false)==PATTERN_WORDS);
    assert(pattern_fixture[0]==guard && pattern_fixture[PATTERN_WORDS+1]==guard);
#endif
    assert(pro112_hold_finish(false) && pro112_hold_finish(false));
    assert(free_count==before-DISPLAY_FRAMES && display_intact() && finished112);
    reject_display_free(base,1);
    assert(pattern_compare(data,true)==PATTERN_WORDS);
    puts("Pro11,2 pin retained through scrub and repeated finish");
    /* Cold boot for the independent allocator fixtures that follow. */
    desktop_ticket=display_hold=(struct display_ticket){0};
    retain112=finished112=false;
    hhdm=0;
    reset();
    return;
#endif
    hhdm=0;
    puts("Pro11,2 CPU pattern: mapping refusal, full pitch, corruption, guards and scrub passed");
    assert(pmm_alloc_frames_above(DISPLAY_FRAMES,base)==base);
    assert(pro112_reservation_trial(base) && free_count==before-DISPLAY_FRAMES);
    assert(!desktop_ticket.base && pro112_hold_finish(false) && irq_enabled && !latency_depth);
    puts("Pro11,2 desktop hold: IRQ state, allocation pressure, corruption, failure and exit passed");
    puts("Pro11,2 reservation: conflicts, exclusion, stale release, rollback and reuse passed");
}
