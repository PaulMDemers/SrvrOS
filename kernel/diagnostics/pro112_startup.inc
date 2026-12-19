/* PIPEADSL is already in the validated pipe window. Capture only into
 * static RAM during forcewake. A bad sample must not inhibit restoration.
 * A poll brackets the live-address load, not the physical latch edge. */
enum { START112_EARLY=12, START112_DSL=0x70000 };
struct start112_point {
    uint64_t us;
    uint32_t line;
};
struct start112_poll {
    struct start112_point lo,hi;
    uint32_t live,delta,frame;
};
struct start112_trace {
    struct start112_point before,after;
    struct start112_poll old,changed,accepted;
    unsigned polls,first_new;
};
static struct start112_trace startup112[START112_EARLY+1];

static struct start112_point start112_lo(void) {
    uint64_t us=timer_monotonic_us();
    return (struct start112_point){us,load(START112_DSL)};
}
static struct start112_point start112_hi(void) {
    uint32_t line=load(START112_DSL);
    return (struct start112_point){timer_monotonic_us(),line};
}
static void start112_report(void) {
    for (unsigned n=0;n<fp112.latches;n++) {
        if (n>=START112_EARLY && n+1!=fp112.total) continue;
        const struct start112_trace *t=&startup112[n<START112_EARLY ? n : START112_EARLY];
        console_printf("pro112-start: n=%u to=%x arm=%u latch=%u last=%u polls=%u changed=%u lo=%u line0=%u hi=%u line1=%u\n",
            (uint64_t)n,(uint64_t)fp112_surface(n+1),(uint64_t)fp112.first[n],
            (uint64_t)fp112.latch[n],(uint64_t)fp112.last[n],(uint64_t)t->polls,(uint64_t)t->first_new,
            t->before.us,(uint64_t)t->before.line,t->after.us,(uint64_t)t->after.line);
        const struct start112_poll *points[]={&t->old,&t->changed,&t->accepted};
        for (unsigned j=0;j<3;j++) {
            const struct start112_poll *v=points[j];
            console_printf("pro112-scan: n=%u phase=%u live=%x delta=%u frame=%u lo=%u line0=%u hi=%u line1=%u\n",
                (uint64_t)n,(uint64_t)j,(uint64_t)v->live,(uint64_t)v->delta,(uint64_t)v->frame,
                v->lo.us,(uint64_t)v->lo.line,v->hi.us,(uint64_t)v->hi.line);
        }
    }
}
