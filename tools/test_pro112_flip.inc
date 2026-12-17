static uint32_t fp112_original(unsigned i) {
    assert(i<FP112_SPAN && slot[COUNT(pages)+19+i/1024]==BASE+0x200000+4096*(i/1024));
    return live_table[i]^(fail==ORIGINAL && i==FP112_SPAN-1);
}
static void fp112_store(uint32_t to) {
    assert(plane_rw && requests==1 && disables==1 && posts==1 && writes==LIVE);
    assert(fp112.arms==fp112.latches+1 && fp112.arms<=2);
    assert(to==(fp112.arms==1 ? FP112_PRIVATE : 0));
    if (fail!=NO_SURF) test_surf=to;
}
static bool fp112_pause(void) {
    clock_us+=100;
    if (fail==NO_CLOCK) return false;
    if (fail==FROZEN) return true;
    if (++ticks%160) return true;
    test_frame++;
    if (fail==NO_LIVE || (fail==RESTORE && fp112.arms==2)) return true;
    if (test_live!=test_surf) {
        test_live=test_surf;
        if (fail!=NO_COUNT) test_count+=fail==DOUBLE ? 2 : 1;
    } else if (fail==REVERT) test_live=0;
    if (fail==FOREIGN) test_live=0x1000;
    if (fail==LATE_GUARD && fp112.arms==2) live_table[FP112_SPAN-1]=0;
    return true;
}
