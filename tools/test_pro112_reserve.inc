/* Included by the private build of the PMM host harness. The fake HHDM
 * is deliberately unset: a reservation must never touch payload bytes. */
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
    irq_enabled=false;
    assert(pro112_reservation_trial(base) && !irq_enabled && !latency_depth);
    irq_enabled=true;
    assert(pro112_reservation_trial(base) && irq_enabled && !latency_depth);
    assert(free_count==before && display_span(base,PMM_FRAME_FREE));
    assert(pmm_alloc_frames_above(DISPLAY_FRAMES,base)==base);
    assert(pro112_reservation_trial(base) && free_count==before-DISPLAY_FRAMES);
    puts("Pro11,2 reservation: conflicts, exclusion, stale release, rollback and reuse passed");
}
