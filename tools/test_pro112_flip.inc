static uint32_t fp112_original(unsigned i) {
    assert(i<FP112_SPAN && slot[COUNT(pages)+FP112_ORIGINAL+i/1024]==BASE+0x200000+4096*(i/1024));
    return live_table[i]^(fail==ORIGINAL && i==FP112_SPAN-1);
}
static void fp112_store(uint32_t to) {
    assert(plane_rw && (requests&1) && disables==1 && posts==1 && writes==RAM112_PAGES);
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
    if (fail==LATE_SECOND && fp112.arms==FP112_N-2) live_table[SLOT112+6144+FP112_SPAN-1]=0;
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
    assert(base==0x800000 && ticket==1 && n==fp112.latches && n<FP112_N-1 && back==n%2);
    assert(test_live==test_surf && test_live!=(back ? 0x15800000u : 0x14000000u));
#if defined(SRVROS_PRO112_COMPOSITE) || defined(SRVROS_PRO112_PRESENT)
    if (fail==FIRST_REFUSAL && !n) return false;
#endif
    if (fail==EARLY && n==0) clock_us+=HSW_HELD_US-1000000;
    if (fail==REVERT && n==1) test_live=0;
    return !(fail==DRAW_STOP && n==151);
}
#endif
#ifdef SRVROS_PRO112_LIVE
bool live112_pinned(void) {
    return test_users && !(fail==LOST_TOKEN && fp112.latches);
}
static void test_service(void *arg) {
    assert(arg && fp112.arms==fp112.latches && test_users);
}
bool pro112_live_copy(uint64_t base,uint64_t ticket,unsigned n,const void *pair,const uint32_t *dirty) {
    assert(test_users && pair && dirty);
    if (fail==FIRST_REFUSAL) return false;
    return pro112_motion_draw(base,ticket,n,n&1);
}
bool pro112_live_finish(uint64_t base,uint64_t ticket,const void *pair,unsigned n) {
    assert(test_users && base==0x800000 && ticket==1 && pair && n==live112.submitted);
    return true;
}
bool pro112_live_clear(uint64_t base,uint64_t ticket) {
    assert(!test_users && base==0x800000 && ticket==1 && !test_live && !test_surf);
    return true;
}
bool live112_client(void) {
    if (fail==NO_BEGIN) return true;
    test_users=true;
    uint32_t data=0;
    live112_checkpoint(test_service,&data);
    unsigned n=0;
    while (n<(fail==CLIENT_EXIT ? 90u : PRO112_CLIENT_LIMIT) && live112_frame(n,&data,&data)) {
        n++;
#ifdef SRVROS_PRO112_INTERACTIVE
        if (fail==RH_OK || fail==CLIENT_EXIT || fail==RESUME_TIMEOUT) {
            if (n==2) assert(live112_dim(true));
            if (fail==CLIENT_EXIT && n==90) assert(live112.off_at);
        }
        if (fail==RH_OK) {
            if (n==7 || n==12) assert(live112_dim(true));
            if ((n>=3 && n<=5) || (n>=8 && n<=10) || (n>=13 && n<=313)) {
                assert(live112.off_at && !(requests&1));
                clock_us+=n==13 ? 10000000 : 500000;
            } else assert(!live112.off_at && (requests&1));
            /* Restore on activity after more than 256 releases and 105 s. */
            if (n==313) assert(live112_dim(false) && !live112.off_at && (requests&1));
        }
        if (fail==RH_OK && (n==5 || n==10)) {
            assert(!live112_sleep_begin()); /* Inside a presentation service window. */
            live112_checkpoint(NULL,NULL);
            uint64_t prior=live112.r->verified_frame;
            assert(live112_sleep_begin() && !live112_sleep_begin());
            clock_us+=90000000;
            assert(live112_sleep_end() && !live112_sleep_end());
            assert(live112.r->verified_frame-prior>=90000000 && live112.submitted==n);
            live112_checkpoint(test_service,&data);
        }
#endif
    }
    live112_checkpoint(NULL,NULL);
    bool clean=live112_end(&data,n,n!=PRO112_CLIENT_LIMIT);
    test_users=false;
    return clean;
}
#endif
