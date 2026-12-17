/* Pro11,2 one-shot adaptation of the Air primary flip. No change to stride,
 * fences, timing, offsets or control. Never unbind on an uncertain latch. */
enum { FP112_PRIVATE=SLOT112*4096, FP112_SURF=0x7019c, FP112_LIVE=0x701ac,
       FP112_COUNT=0x70044, FP112_FRAME=0x70040, FP112_SPAN=LIVE+128 };
_Static_assert(FP112_SPAN<=(unsigned)WORDS112 && FP112_SPAN<=6*1024 &&
               !(FP112_PRIVATE&0x3ffff) && COUNT(wake_pages112)==25,"Retina flip coverage");
static struct {
    unsigned arms,latches,spans;
    uint32_t count[3],first[2],latch[2],last[2];
} fp112;
#ifdef PRO112_HOST
static uint32_t fp112_original(unsigned);
static void fp112_store(uint32_t);
static bool fp112_pause(void);
#else
static uint32_t fp112_original(unsigned i) {
    return ((volatile const uint32_t *)(WAKE112_VA+19*4096))[i];
}
static void fp112_store(uint32_t address) {
    *(volatile uint32_t *)(WINDOW+6*4096+0x19c)=address;
}
static bool fp112_pause(void) { return timer_delay_us(100); }
#endif
static bool fp112_page(void) {
    return wake_owner112 && wake_owner112->flip_window && pages[6]==0x70000 &&
        vmm_kernel_mmio_page_matches(wake_owner112->cr3,WINDOW+6*4096,BASE+0x70000,39,true);
}
/* Keep checking the restored count during reverse GGTT writes. The
 * ordinary route guard also verifies both programmed and live addresses. */
static bool fp112_return_valid(void) {
    return fp112.spans<3 || (fp112_page() && fp112.latches==2 &&
           load(FP112_COUNT)==fp112.count[2] && !load(FP112_SURF) && !load(FP112_LIVE));
}
static bool fp112_state(struct hsw_wake_result *r,const struct hsw_wake_io *io,unsigned n) {
    return n<=2 && fp112.arms==n && fp112.latches==n && fp112_page() &&
        wake_owner112->expected_surface==(n==1 ? FP112_PRIVATE : 0) &&
        load(FP112_COUNT)==fp112.count[n] && rh112_guard(r,io) &&
        pro112_pinned(rh112.base,rh112.ticket) && load(FP112_COUNT)==fp112.count[n] &&
        hsw_wake_held(r,io);
}
static bool fp112_coverage(struct hsw_wake_result *r,const struct hsw_wake_io *io,unsigned n) {
    if (!fp112_state(r,io,n)) return false;
    for (unsigned j=0;j<6;j++) if (wake_pages112[19+j]!=0x200000+j*4096) return false;
    for (unsigned i=0;i<FP112_SPAN;i++) {
        uint32_t src=entries112[i],dst=i<LIVE ? lease112.copy[i+1] : entries112[SLOT112+i];
        if (!(src&1) || !(dst&1) || fp112_original(i)!=src || rh112_read(i+1)!=dst) return false;
    }
    if (!fp112_state(r,io,n)) return false;
    fp112.spans++;
    return true;
}
static bool fp112_one(struct hsw_wake_result *r,const struct hsw_wake_io *io,unsigned n) {
    if (n>=2 || !fp112_coverage(r,io,n)) return false;
    uint32_t from=n ? FP112_PRIVATE : 0, to=n ? 0 : FP112_PRIVATE;
    uint32_t first=load(FP112_FRAME),previous=first,hold=n ? 3 : 300;
    if ((n && first<fp112.last[n-1]) || first>=UINT32_MAX-hold-40) return false;
    fp112.first[n]=first;
    fp112.arms++;
    fp112_store(to);
    if (load(FP112_SURF)!=to) return false;
    for (unsigned poll=0;poll<HSW_HELD_US/100;poll++) {
        if (!fp112_pause() || !hsw_wake_held(r,io) || !fp112_page()) return false;
        uint32_t live=load(FP112_LIVE),delta=load(FP112_COUNT)-fp112.count[n];
        uint32_t frame=load(FP112_FRAME);
        if (delta>1 || frame<previous || frame-first>hold+6 ||
            (live!=from && live!=to) || load(FP112_SURF)!=to) return false;
        previous=frame;
        if (fp112.latches==n) {
            if (frame-first>4) return false;
            if (live!=to || delta!=1 || frame==first) continue;
            fp112.latch[n]=frame;
            fp112.latches++;
            wake_owner112->expected_surface=to;
        }
        if (live!=to || delta!=1) return false;
        if (frame-fp112.latch[n]>=hold) {
            fp112.last[n]=frame;
            fp112.count[n+1]=fp112.count[n]+1;
            return fp112_state(r,io,n+1);
        }
    }
    return false;
}
static bool fp112_pair(struct hsw_wake_result *r,const struct hsw_wake_io *io) {
    if (rh112.bound!=LIVE || rh112.restored || rh112.flushes!=1 || fp112.arms || !fp112_page())
        return false;
    fp112.count[0]=load(FP112_COUNT);
    return fp112.count[0]<UINT32_MAX-2 && fp112_one(r,io,0) && fp112_one(r,io,1) &&
           fp112_coverage(r,io,2);
}
static void fp112_report(void) {
    console_printf("pro112-flip: v=2 arms=%u latches=%u spans=%u pages=5303 count0=%u count1=%u count2=%u first0=%u latch0=%u last0=%u first1=%u latch1=%u last1=%u\n",
        (uint64_t)fp112.arms,(uint64_t)fp112.latches,(uint64_t)fp112.spans,
        (uint64_t)fp112.count[0],(uint64_t)fp112.count[1],(uint64_t)fp112.count[2],
        (uint64_t)fp112.first[0],(uint64_t)fp112.latch[0],(uint64_t)fp112.last[0],
        (uint64_t)fp112.first[1],(uint64_t)fp112.latch[1],(uint64_t)fp112.last[1]);
}
