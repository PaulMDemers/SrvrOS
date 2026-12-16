/* Boot CPU only, after return of the wake and HDA leases. Repaint
 * the full progress area on each edge. Stop on a missed window. */
enum { MOTION_STEP=8, MOTION_WIDTH=160, MOTION_LEG=(PROGRESS_WIDTH-MOTION_WIDTH)/MOTION_STEP,
       MOTION_COUNT=4*MOTION_LEG+1 };
_Static_assert(MOTION_COUNT==401 && PROGRESS_WIDTH==960, "banner receipt geometry");
static uint32_t motion_saved[PROGRESS_ROWS][PROGRESS_WIDTH];
static struct {
    unsigned drawn, checked, last_line;
    uint64_t longest;
    bool restored, complete;
} motion;

static bool motion_plane(struct backing_adapter *a)
{
    uint32_t ctl,stride,surface,live;
    return backing_read(a,0x70180,&ctl) && ctl==PROGRESS_PLANE &&
        backing_read(a,0x70188,&stride) && stride==4*PROGRESS_PITCH &&
        backing_read(a,0x7019c,&surface) && !(surface&~8u) &&
        backing_read(a,0x701ac,&live) && !live;
}

static bool motion_run(struct backing_adapter *a,struct display_access_token *token)
{
    volatile uint32_t *fb=progress_pixels(a->common.cr3);
    if (!fb || !motion_plane(a)) return false;
    for (unsigned y=0;y<PROGRESS_ROWS;y++)
        for (unsigned x=0;x<PROGRESS_WIDTH;x++)
            motion_saved[y][x]=fb[y*PROGRESS_PITCH+x];

    static uint32_t stripe[PROGRESS_WIDTH];
    uint32_t frame;
    if (!backing_read(a,0x70040,&frame)) return false;
    uint64_t start=now(NULL),previous=start;
    for (unsigned i=0;i<=MOTION_COUNT;i++) {
        /* Prepare the entire row before waiting for the next edge. */
        unsigned phase=i%(2*MOTION_LEG);
        unsigned left=MOTION_STEP*(phase>MOTION_LEG ? 2*MOTION_LEG-phase : phase);
        for (unsigned x=0;x<PROGRESS_WIDTH;x++)
            stripe[x]=(x-left<MOTION_WIDTH) ? 0xffdf00 : 0x0044cc;
        uint32_t next,line;
        unsigned polls=0;
        uint64_t at;
        do {
            at=now(NULL);
            if (++polls>1000000 || at-previous>24000 || at-start>7000000 ||
                !backing_read(a,0x70040,&next)) return false;
        } while (next==frame);
        if (next-frame!=1 || (i && at-previous<12000) ||
            !display_access_held(token) || !wake_irq_off() || !context_wp() ||
            !motion_plane(a) || !backing_read(a,0x70000,&line) ||
            line<767 || line>772) return false;
        frame=next;
        previous=at;
        for (unsigned y=0;y<PROGRESS_ROWS;y++) {
            const uint32_t *row=i==MOTION_COUNT ? motion_saved[y] : stripe;
            for (unsigned x=0;x<PROGRESS_WIDTH;x++)
                fb[y*PROGRESS_PITCH+x]=row[x];
        }
        __asm__ volatile("mfence":::"memory");
        motion.drawn++;
        unsigned last=PROGRESS_WIDTH-1;
        if (fb[(PROGRESS_ROWS-1)*PROGRESS_PITCH+last] !=
            (i==MOTION_COUNT ? motion_saved[PROGRESS_ROWS-1][last] : stripe[last])) return false;
        uint32_t end;
        if (!backing_read(a,0x70000,&end) || !backing_read(a,0x70040,&next)) return false;
        uint64_t elapsed=now(NULL)-at;
        if (elapsed>motion.longest) motion.longest=elapsed;
        if (end>motion.last_line) motion.last_line=end;
        if (next!=frame || end<line || end>=800 || elapsed>500) return false;
        motion.checked++;
    }
    for (unsigned y=0;y<PROGRESS_ROWS;y++)
        for (unsigned x=0;x<PROGRESS_WIDTH;x++)
            if (motion_saved[y][x]!=fb[y*PROGRESS_PITCH+x]) return false;
    motion.restored=true;
    return true;
}

static void air71_motion(void)
{
    struct scanout_handoff_snapshot s;
    struct backing_adapter a;
    struct display_access_token token={0};
    if (!air71_frame.complete || air71_peers.links!=2 || panel_timing.edges!=5 ||
        motion.drawn || !intel_window_handoff_snapshot(&s) || !trial_adapter(&a)) return;
    for (unsigned i=0;i<5;i++) {
        if (panel_timing.line[i]!=767) return;
        if (i) {
            uint64_t dt=panel_timing.timestamp[i]-panel_timing.timestamp[i-1];
            if (dt<16000 || dt>17300) return;
        }
    }
    if (!display_access_acquire(0x41495237314dull,&token)) return;
    bool ok=false;
    if (display_present_handoff_idle() && intel_window_handoff_revalidate(&s)) {
        if (backing_map(&a,0x70000)) {
            ok=motion_run(&a,&token);
            if (!backing_unmap(&a)) trial_mapping_fault=true;
        }
        uint64_t old;
        if (vmm_virt_to_phys_in_space(a.common.cr3,BACKING_VA,&old)) trial_mapping_fault=true;
        if (!trial_mapping_fault && !intel_window_handoff_revalidate(&s)) ok=false;
    }
    motion.complete=display_access_release(&token,!trial_mapping_fault) && ok && !trial_mapping_fault;
}
