/* Private to the automatic diagnostic. Keep only scalar timing evidence.
 * One token follows the caller across yields. No user mappings are pinned. */
enum { SURFACE_CAP=32 };
static struct {
    struct surface_sample {
        uint64_t start,end,held,depth,points,failed;
        struct pro121_slice slice;
    } rows[SURFACE_CAP];
    unsigned count,invalid;
} surface_audit;

unsigned pro121_surface_begin(unsigned held) {
    if(!order.active)return 0;
    struct thread *t=thread_at(current_thread);
    if(surface_audit.count==SURFACE_CAP || t->surface_token || t->combined_frame) {
        surface_audit.invalid++;
        return 0;
    }
    struct surface_sample *s=&surface_audit.rows[surface_audit.count++];
    s->start=pro121_startup_stamp();
    s->held=held;
    s->depth=io_depth;
    if(held && io_depth==1 && io_owner==current_thread && order.claim &&
       current_thread==order.slot && t->identity==order.identity &&
       t->io_syscall==SYS_GUI_SURFACE_COPY && timer_reference_ready()) {
        s->slice.active=1;
        s->slice.since=timer_monotonic_us();
    }
    t->surface_token=surface_audit.count;
    return t->surface_token;
}

static struct pro121_slice *surface_checkpoint(struct thread *t) {
    if(!t->surface_token)return NULL;
    struct surface_sample *s=&surface_audit.rows[t->surface_token-1];
    s->points++;
    if(!s->slice.active)return NULL;
    if(!order.active || io_depth!=1 || io_owner!=current_thread ||
       current_thread!=order.slot || t->identity!=order.identity ||
       t->io_syscall!=SYS_GUI_SURFACE_COPY) {
        surface_audit.invalid++;
        return NULL;
    }
    return &s->slice;
}

void pro121_surface_end(unsigned token,int64_t result) {
    if(!token)return;
    struct thread *t=thread_at(current_thread);
    struct surface_sample *s=&surface_audit.rows[token-1];
    s->end=pro121_startup_stamp();
    s->failed=result!=0;
    if(t->surface_token!=token || !s->start || s->end<=s->start ||
       (s->held && (io_owner!=current_thread || s->depth!=io_depth)))
        surface_audit.invalid++;
    t->surface_token=0;
}

static void surface_report(void) {
    console_printf("pro121-surface: 1 250 %u %u\n",(uint64_t)surface_audit.count,
        (uint64_t)surface_audit.invalid);
    for(unsigned i=0;i<surface_audit.count;i++) {
        const struct surface_sample *s=&surface_audit.rows[i];
        const struct pro121_slice *b=&s->slice;
        console_printf("pro121-readback: %u %u %u %u %u %u %u %u %u %u %u %u\n",
            (uint64_t)i,s->start,s->end,s->held,s->depth,s->points,s->failed,
            b->active,b->checks,b->yields,b->minimum,b->maximum);
    }
}
