static uint32_t fp112_original(unsigned i) {
    assert(i<FP112_SPAN && slot[COUNT(pages)+FP112_ORIGINAL+i/1024]==BASE+0x200000+4096*(i/1024));
    return live_table[i]^(fail==ORIGINAL && i==FP112_SPAN-1);
}
static void fp112_store(uint32_t to) {
    assert(plane_rw && requests==1 && disables==1 && posts==1 && writes==RAM112_PAGES);
    assert(fp112.arms==fp112.latches+1 && fp112.arms<=FP112_N);
    assert(to==(fp112.arms==fp112.total ? 0 : fp112.arms%2 ? 0x14000000u : 0x15800000u));
    assert(to!=test_live);
    if (fail!=NO_SURF) test_surf=to;
}
static bool fp112_pause(void) {
    clock_us+=100;
    if (fail==NO_CLOCK) return false;
    if (fail==FROZEN) return true;
    if (++ticks%160) return true;
    test_frame++;
    if (fail==NO_LIVE || (fail==RESTORE && fp112.arms==fp112.total)) return true;
#ifdef SRVROS_PRO112_MOTION
    if (fail==SECOND_STALE && fp112.arms==2) return true;
    if (fail==MID_COUNT && fp112.arms==130) test_count++;
    if (fail==LATE_SECOND && fp112.arms==299) live_table[SLOT112+6144+FP112_SPAN-1]=0;
#endif
    if (test_live!=test_surf) {
        test_live=test_surf;
        if (fail!=NO_COUNT) test_count+=fail==DOUBLE ? 2 : 1;
    } else if (fail==REVERT) test_live=0;
    if (fail==FOREIGN) test_live=0x1000;
    if (fail==LATE_GUARD && fp112.arms==fp112.total) live_table[FP112_SPAN-1]=0;
    return true;
}
#ifdef SRVROS_PRO112_MOTION
bool pro112_motion_draw(uint64_t base,uint64_t ticket,unsigned n,unsigned back) {
    assert(base==0x800000 && ticket==1 && n==fp112.latches && n<300 && back==n%2);
    assert(test_live==test_surf && test_live!=(back ? 0x15800000u : 0x14000000u));
#if defined(SRVROS_PRO112_COMPOSITE) || defined(SRVROS_PRO112_PRESENT)
    if (fail==FIRST_REFUSAL && !n) return false;
#endif
    if (fail==EARLY && n==0) clock_us+=7000000;
    if (fail==REVERT && n==1) test_live=0;
    return !(fail==DRAW_STOP && n==151);
}
#endif
