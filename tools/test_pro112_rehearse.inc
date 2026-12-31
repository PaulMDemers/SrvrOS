enum rh_failure { RH_OK,
#ifdef SRVROS_PRO112_MOTION
                  EARLY,
#if defined(SRVROS_PRO112_COMPOSITE) || defined(SRVROS_PRO112_PRESENT)
                  FIRST_REFUSAL,
#elif defined(SRVROS_PRO112_LIVE)
                  FIRST_REFUSAL, NO_BEGIN, CLIENT_EXIT, LOST_TOKEN,
#endif
#endif
                  TRANSLATED, NO_PIN, BAD_CACHE, TABLE_DRIFT, BEFORE, GUARD, PARTIAL,
                  PLANE, FLUSH1, BOUND, UNDO, FLUSH2, AFTER, LOST_PIN,
#ifdef SRVROS_PRO112_FLIP
                  ORIGINAL, PRIVATE_GUARD, NO_SURF, NO_CLOCK, NO_LIVE, NO_COUNT, DOUBLE, REVERT,
                  FOREIGN, RESTORE, LATE_GUARD, FROZEN, COUNT_WRAP, FRAME_WRAP, LATE_COUNT,
#endif
#ifdef SRVROS_PRO112_DUAL
                  SECOND_BIND, FIRST_UNDO, INTERNAL_TAIL, SECOND_PREFETCH, SECOND_BEFORE,
#endif
#ifdef SRVROS_PRO112_MOTION
                  DRAW_STOP, SECOND_STALE, MID_COUNT, LATE_SECOND,
#endif
#ifdef SRVROS_PRO112_INTERACTIVE
                  RESUME_TIMEOUT,
#endif
                  FINAL_DRIFT };
static enum rh_failure fail;
static unsigned writes,posts;
#ifdef SRVROS_PRO112_FLIP
#include "test_pro112_flip.inc"
#endif
static struct air61_read_pass_result sample112;
const struct air61_read_series_result *vmm_air61_read_window_result(void) {
    static const struct air61_read_series_result s={.state=AIR61_READ_COMPLETE,.attempted=true,.started=2,.retired=2,.root=0x1000};
    return &s;
}
const struct air61_read_pass_result *vmm_air61_read_window_pass(unsigned p) {
    sample112=(struct air61_read_pass_result){.attempts=12,.reads=12,
        .offsets={28,0,12,8,12,20,16,20,36,32,36,28},
        .values={0,16,0xc00000,0x20660462,0xc00000,0,0xf0101a,0,0,0,0,0}};
    if (p && fail==TRANSLATED) sample112.values[11]=1u<<31;
    return &sample112;
}
bool pro112_publication_cache(uint64_t root,uint64_t base) {
    return root==0x1000 && base==0x800000 && fail!=BAD_CACHE;
}
bool pro112_pinned(uint64_t base,uint64_t ticket) {
    return base==0x800000 && ticket==1 && fail!=NO_PIN && !(posts==2 && fail==LOST_PIN);
}
bool pro112_pin_flush(uint64_t base,uint64_t ticket) { return pro112_pinned(base,ticket); }
static uint32_t rh112_read(unsigned n) {
    assert(n<=WORDS112+1 && (requests&1) && disables==1);
    bool wrong=(fail==BEFORE && !writes && n==LIVE) || (fail==GUARD && n==0) ||
        (fail==BOUND && posts==1 && n==WORDS112) || (fail==AFTER && posts==2 && n==1);
#ifdef SRVROS_PRO112_FLIP
    if (fail==PRIVATE_GUARD && posts==1 && n==FP112_SPAN && rh112.checks==2) wrong=true;
#endif
#ifdef SRVROS_PRO112_DUAL
    if ((fail==INTERNAL_TAIL && posts==1 && n==LIVE+128) ||
        (fail==SECOND_PREFETCH && posts==1 && n==6144+LIVE+128) ||
        (fail==SECOND_BEFORE && !writes && n==6145)) wrong=true;
#endif
    return live_table[SLOT112-1+n]^wrong;
}
static void rh112_store(unsigned k,uint32_t word) {
    assert((requests&1) && disables==1 && park112.verified==2 && k<WORDS112);
    assert(slot[COUNT(pages)+11+k/1024]==BASE+0x250000+4096*(k/1024));
    assert(writes<2*RAM112_PAGES);
    unsigned page=writes<RAM112_PAGES ? writes : 2*RAM112_PAGES-1-writes;
    assert(k==(page<LIVE ? page : page+969));
    assert(word==(writes<RAM112_PAGES ? 0x800001+4096*page : STOLEN+1));
#ifdef SRVROS_PRO112_FLIP
    if (writes==RAM112_PAGES && fail==LATE_COUNT) test_count++;
    if (writes>=RAM112_PAGES) assert(fp112.latches==fp112.total && fp112.spans==fp112.total+1 && !test_live && !test_surf);
#endif
    writes++;
    if (fail==PLANE && writes==1) bad_reg=0x70188;
    if ((fail==PARTIAL && writes==2587) || (fail==UNDO && writes==RAM112_PAGES+1)) return;
#ifdef SRVROS_PRO112_DUAL
    if ((fail==SECOND_BIND && writes==LIVE+1) ||
        (fail==FIRST_UNDO && writes==RAM112_PAGES+LIVE+1)) return;
#endif
    live_table[SLOT112+k]=word;
}
static bool rh112_invalidate(void) {
    assert(slot[COUNT(pages)+RH112_FLUSH]==BASE+0x101000 && writes==(posts+1)*RAM112_PAGES);
    posts++;
    if (posts==2 && fail==FINAL_DRIFT) live_table[17]^=1;
    return !(posts==1 && fail==FLUSH1) && !(posts==2 && fail==FLUSH2);
}
static void wake_test112(void) {
    char cmd[]="srvros.storage=ram srvros.workspace-volume=0e535900 srvros.trackpad=gestures "
        "srvros.desktop=retina-trial srvros.desktop-release=50182200aeb47f6f "
#ifdef SRVROS_PRO112_MOTION
#ifdef SRVROS_PRO112_INTERACTIVE
        "srvros.vtd-window=pro112-read-only srvros.pro112-interactive=once";
#elif defined(SRVROS_PRO112_APPS)
        "srvros.vtd-window=pro112-read-only srvros.pro112-apps=once";
#elif defined(SRVROS_PRO112_LIVE)
        "srvros.vtd-window=pro112-read-only srvros.pro112-live=once";
#elif defined(SRVROS_PRO112_PRESENT)
        "srvros.vtd-window=pro112-read-only srvros.pro112-present=once";
#elif defined(SRVROS_PRO112_COMPOSITE)
        "srvros.vtd-window=pro112-read-only srvros.pro112-composite=once";
#elif defined(SRVROS_PRO112_IMMEDIATE)
        "srvros.vtd-window=pro112-read-only srvros.pro112-immediate=once";
#elif defined(SRVROS_PRO112_STARTUP)
        "srvros.vtd-window=pro112-read-only srvros.pro112-startup=once";
#else
        "srvros.vtd-window=pro112-read-only srvros.pro112-motion=once";
#endif
    assert(COUNT(wake_pages112)==31 && RH112_FLUSH==24);
    for (unsigned i=0;i<31;i++)
        assert(wake_writable112(i)==(i==0 || i==6 || (i>=11 && i<=22) || i==24));
#elif defined(SRVROS_PRO112_DUAL)
        "srvros.vtd-window=pro112-read-only srvros.pro112-dual=once";
    assert(COUNT(wake_pages112)==25 && RH112_FLUSH==24);
    for (unsigned i=0;i<25;i++)
        assert(wake_writable112(i)==(i==0 || i==6 || (i>=11 && i<=22) || i==24));
#elif defined(SRVROS_PRO112_FLIP)
        "srvros.vtd-window=pro112-read-only srvros.pro112-flip=once";
#else
        "srvros.vtd-window=pro112-read-only srvros.pro112-rehearse=once";
#endif
    assert(pro112_wake_recipe(cmd));
#ifdef SRVROS_PRO112_INTERACTIVE
    char *mode=strstr(cmd,"interactive=once");
    assert(mode);
    memcpy(mode+12,"full",4);
    assert(pro112_wake_recipe(cmd));
    mode[15]='x';
    assert(!pro112_wake_recipe(cmd));
    memcpy(mode+12,"home",4);
    assert(pro112_wake_recipe(cmd));
    mode[15]='x';
    assert(!pro112_wake_recipe(cmd));
    mode[15]='e';
#endif
    *strstr(cmd,"read-only")='x';
    assert(!pro112_wake_recipe(cmd));
    struct limine_memmap_entry e={.base=OP_NVS112,.length=OP_SIZE112,.type=LIMINE_MEMMAP_ACPI_NVS};
    entries[0]=&e;
    struct observation o={.gpu=&gpu,.cr3=0x1000,.complete=true};
    o.s[1]=(struct snapshot){.well={0xc0000000,0x40000000,0x40000000,0x40000000},
        .ddi=0x82010006,.conf=0xc0000008,.source=0x0b3f0707,.plane={0x98000400,0,11776},
        .fence={1,0x021ff05b}};
    struct gt112 g={.o=&o};
    wake_fixture=true;
    op_boxes=31;
    for (unsigned i=0;i<FULL;i++) entries112[i]=STOLEN+1+(i<16384 ? 4096*i : 0);
    memset(&lease112,0,sizeof(lease112));
    lease112.candidate=0x800000;
    lease112.original=hash112(entries112,FULL);
    memcpy(lease112.copy,entries112+SLOT112-1,sizeof(lease112.copy));
    assert(pro112_bind_begin(0x800000,1));
    for (fail=RH_OK;fail<=FINAL_DRIFT;fail++) {
        reset_park();
#ifdef SRVROS_PRO112_INTERACTIVE
        lose_resume=fail==RESUME_TIMEOUT;
#endif
#ifdef SRVROS_PRO112_LIVE
        memset(&live112,0,sizeof(live112));
#endif
        writes=posts=0;
#ifdef SRVROS_PRO112_FLIP
        memset(&fp112,0,sizeof(fp112));
        test_frame=fail==FRAME_WRAP ? UINT32_MAX-20 : 100;
        test_count=fail==COUNT_WRAP ? UINT32_MAX-1 : 5;
        test_surf=test_live=ticks=0;
        plane_rw=false;
#endif
        memset(&rh112,0,sizeof(rh112));
        memcpy(live_table,entries112,sizeof(live_table));
        if (fail==TABLE_DRIFT) live_table[FULL-1]^=1;
        bool clean=wake_trial112(&g,&map,true);
#if defined(SRVROS_PRO112_COMPOSITE) || defined(SRVROS_PRO112_PRESENT)
        if (fail==DRAW_STOP || fail==FIRST_REFUSAL) {
            unsigned count=fail==DRAW_STOP ? 152 : 0;
            assert(clean && rh112.done && rh112.restored==RAM112_PAGES && posts==2);
            assert(fp112.refused && fp112.produced==(count ? 151u : 0u));
            assert(fp112.arms==count && fp112.latches==count && !test_live && !test_surf);
            assert(!plane_rw && !memcmp(live_table,entries112,sizeof(live_table)));
            continue;
        }
        if (fail==RH_OK) assert(!fp112.refused && fp112.produced==300);
#endif
#ifdef SRVROS_PRO112_LIVE
        if (fail==FIRST_REFUSAL || fail==NO_BEGIN || fail==CLIENT_EXIT || fail==DRAW_STOP || fail==EARLY) {
            unsigned expected=fail==CLIENT_EXIT ? 91 : fail==DRAW_STOP ? 152 : fail==EARLY ? 2 : 0;
            assert(clean && live112.retired && fp112.arms==expected && fp112.latches==expected);
            assert(!test_live && !test_surf && rh112.done && posts==2 && !plane_rw);
            assert(!memcmp(live_table,entries112,sizeof(live_table)));
            continue;
        }
#ifdef SRVROS_PRO112_INTERACTIVE
        if (fail==RESUME_TIMEOUT) {
            assert(!clean && live112.uncertain && !rh112.restored && !live112.retired);
            assert(requests==3 && fp112.latches==3 && fp112.arms==3);
            continue;
        }
#endif
        if (fail==LOST_TOKEN) {
            assert(!clean && !rh112.restored && fp112.latches==1);
            continue;
        }
#endif
        assert(clean==(fail<BEFORE));
#ifdef SRVROS_PRO112_MOTION
        if (fail==EARLY) {
            assert(clean && fp112.total<FP112_N && fp112.total>=2 && fp112.latches==fp112.total);
            assert(!plane_rw && !test_live && !test_surf && rh112.done && posts==2);
            continue;
        }
#endif
        if (fail==RH_OK) {
#ifdef SRVROS_PRO112_MOTION
#ifdef SRVROS_PRO112_LIVE
            assert(live112.retired && live112.compared && live112.returned && live112.checkpoints==2*PRO112_CLIENT_LIMIT);
            assert(fp112.arms==FP112_N && fp112.latches==FP112_N && fp112.spans==FP112_N+1 && !test_live && !test_surf);
#ifdef SRVROS_PRO112_INTERACTIVE
            assert(fp112.waits[0]==FP112_N && !fp112.waits[1] && !fp112.waits[2] && !fp112.waits[3]);
            assert(fp112.count[fp112_idx(fp112.total)]==5+FP112_N && clock_us>HSW_HELD_US);
#elif defined(SRVROS_PRO112_APPS)
            for (unsigned i=0;i<PRO112_CLIENT_LIMIT;i++) {
                const struct pipeline112_frame *f=&pipeline112[i];
                assert(f->checked && f->checked<f->copied && f->copied<f->guarded &&
                       f->guarded<f->armed && f->armed<f->accepted);
                if (i) assert(pipeline112[i-1].accepted<f->checked);
            }
#endif
#else
            assert(fp112.arms==301 && fp112.latches==301 && fp112.spans==302 && test_count==306 && !plane_rw);
            for (unsigned i=0;i<301;i++) {
                assert(fp112.latch[i]==fp112.first[i]+1 && fp112.count[i]==5+i);
#if defined(SRVROS_PRO112_STARTUP) && !defined(SRVROS_PRO112_IMMEDIATE)
                assert(fp112.last[i]==fp112.latch[i]+(i<2 ? 36u : i==300 ? 3u : 0u));
#else
                assert(fp112.last[i]==fp112.latch[i]+(i==300 ? 3u : 0u));
#endif
#ifdef SRVROS_PRO112_STARTUP
                if (i<12 || i==300) {
                    const struct start112_trace *t=&startup112[i==300 ? 12 : i];
                    assert(t->before.us<t->after.us && t->after.us<t->old.lo.us);
                    assert(t->old.hi.us<t->changed.lo.us && t->first_new==160 && t->polls==160);
                    assert(t->old.live==fp112_surface(i) && !t->old.delta);
                    assert(t->accepted.live==fp112_surface(i+1) && t->accepted.delta==1);
                    assert(t->changed.lo.line==1799 && t->accepted.hi.line==1799);
                }
#endif
            }
#endif
#elif defined(SRVROS_PRO112_FLIP)
            assert(fp112.arms==2 && fp112.latches==2 && fp112.spans==3 && test_count==7 && !plane_rw);
            assert(fp112.last[0]-fp112.latch[0]==300 && fp112.last[1]-fp112.latch[1]==3);
#endif
            assert(rh112.done && rh112.tables==2 && rh112.checks==3 && posts==2 && writes==2*RAM112_PAGES);
#ifdef SRVROS_PRO112_INTERACTIVE
            assert(live112.intervals==3 && live112.gaps==307 && live112.off_us>=163000000);
            assert(live112.rc6_ticks>=81000000 && live112.rc6_invalid==2);
            assert(live112.idle==GT112_HELD && !live112.off_at && requests==616);
#else
            assert(requests==2);
#endif
            assert(disables==1 && !memcmp(live_table,entries112,sizeof(live_table)));
            for (unsigned i=0;i<COUNT(slot);i++) assert(!slot[i]);
        } else if (fail<BEFORE) assert(!requests && !disables && !writes);
        else {
            assert(disables==1 && requests==(fail==FINAL_DRIFT ? 2u : 1u));
#ifdef SRVROS_PRO112_FLIP
            if (fail>=ORIGINAL && fail<=FRAME_WRAP) assert(writes==RAM112_PAGES && posts==1 && !rh112.restored);
            if (fail==LATE_COUNT) assert(writes==RAM112_PAGES+128 && posts==1);
            if (fail==RESTORE) assert(fp112.latches==FP112_N-1 && test_live==fp112_surface(FP112_N-1));
            if (fail==ORIGINAL || fail==PRIVATE_GUARD) assert(!fp112.arms);
            if (fail==LATE_GUARD) assert(fp112.latches==FP112_N);
#ifdef SRVROS_PRO112_MOTION
            if (fail>=DRAW_STOP && fail<=LATE_SECOND) assert(writes==RAM112_PAGES && posts==1 && !rh112.restored);
            if (fail==DRAW_STOP) assert(fp112.arms==151);
            if (fail==SECOND_STALE) assert(fp112.latches==1);
            if (fail==MID_COUNT) assert(fp112.latches==129);
            if (fail==LATE_SECOND) assert(fp112.latches==FP112_N-2);
#endif
#endif
            if (fail==PLANE) assert(writes==128 && !posts);
            if (fail==PARTIAL) assert(writes==2587 && !posts);
            if (fail==FLUSH1 || fail==BOUND) assert(writes==RAM112_PAGES && posts==1);
            if (fail==UNDO) assert(writes==RAM112_PAGES+1 && posts==1);
#ifdef SRVROS_PRO112_DUAL
            if (fail==SECOND_BEFORE) assert(!writes && !posts);
            if (fail==SECOND_BIND) assert(writes==LIVE+1 && !posts);
            if (fail==FIRST_UNDO) assert(writes==RAM112_PAGES+LIVE+1 && posts==1);
            if (fail==INTERNAL_TAIL || fail==SECOND_PREFETCH) assert(writes==RAM112_PAGES && posts==1);
#endif
        }
    }
    assert(pro112_bind_end(0x800000,1));
    reset_park();
    wake_fixture=false;
    entries[0]=&region;
    puts("Pro11,2 offscreen GGTT: bind, reverse restore, retention and fault injections passed");
}
