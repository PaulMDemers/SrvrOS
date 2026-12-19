/* One CPU, diagnostic only. No pointers, IDs or syscall arguments.
 * Event timestamps belong to the interval ending at the next IRQ0. */
struct window_row {
    uint64_t last[WIN_EVENTS], end, width;
    unsigned kind, pieces, checkpoints, switches, from_halt, caller, resume;
};
static struct {
    struct window_row pending, rows[TICK_CAP];
    uint64_t totals[WIN_EVENTS], start, epoch, dropped, pieces, checkpoints;
    unsigned active;
    bool armed;
} windows;
#include "pro121_budget.inc"
#include "pro121_yield.inc"

static void window_event_at(unsigned event,uint64_t now) {
    windows.totals[event]++;
    windows.pending.last[event]=now;
    if(event==WIN_SWITCH)windows.pending.switches++;
    if(event==WIN_HALT)windows.armed=true;
    if(event==WIN_RETURN)windows.armed=false;
}
void window_event(unsigned event) {
    if(jitter_enabled() && jitter_masked())window_event_at(event,tick_stamp());
}
static void window_dispatch(uint64_t vector) {
    if(vector==32)windows.pending.from_halt=windows.armed;
    windows.armed=false;
}
void window_begin(unsigned kind) {
    if(!kind || !jitter_enabled() || !jitter_masked())return;
    if(windows.active) {windows.dropped++;windows.active=0;return;}
    budget.first=budget.used;
    windows.active=kind;
    windows.epoch=jitter.epoch;
    windows.start=tick_stamp();
}
static unsigned window_finish_at(uint64_t now,bool yielded) {
    unsigned kind=windows.active;
    windows.active=0;
    if(!kind)return 0;
    if(windows.epoch!=jitter.epoch || now<=windows.start) {
        windows.dropped++;
        return kind;
    }
    struct window_row *p=&windows.pending;
    budget_finish(kind,windows.start,now,yielded);
    windows.pieces++;
    p->pieces++;
    if(now-windows.start>p->width) {
        p->kind=kind;
        p->width=now-windows.start;
        p->end=now;
    }
    return kind;
}
void window_end(void) {
    if(jitter_enabled() && jitter_masked())(void)window_finish_at(tick_stamp(),false);
}
void window_checkpoint(void) {
    if(windows.active && jitter_enabled() && jitter_masked()) {
        budget_point(tick_stamp());
        windows.pending.checkpoints++;
        windows.checkpoints++;
    }
}
void window_resume(unsigned tag) {
    if(!jitter_enabled() || !jitter_masked())return;
    windows.pending.resume=tag;
    window_event_at(WIN_RESUME,tick_stamp());
}
unsigned window_yield(unsigned tag) {
    if(!jitter_enabled() || !jitter_masked())return 0;
    record_caller(tag);
    windows.pending.caller=tag;
    uint64_t now=tick_stamp();
    window_event_at(WIN_YIELD,now);
    return window_finish_at(now,true);
}
static void window_save(unsigned n) {
    windows.rows[n]=windows.pending;
    windows.pending=(struct window_row){0};
}
static void window_summary(void) {
    budget_report();
    yield_report();
    const uint64_t *t=windows.totals;
    console_printf("pro121-windows: v=1 %u %u %u %u %u %u %u %u %u %u\n",
        windows.pieces,windows.dropped,windows.checkpoints,t[WIN_YIELD],t[WIN_RESUME],
        t[WIN_SWITCH],t[WIN_SLEEP],t[WIN_WAKE],t[WIN_HALT],t[WIN_RETURN]);
}
static void window_report(unsigned i) {
    const struct window_row *p=&windows.rows[i];
    const uint64_t *v=p->last;
    console_printf("pro121-caller: %u %u %u\n",(uint64_t)i,(uint64_t)p->caller,(uint64_t)p->resume);
    console_printf("pro121-window: %u %u %u %u %u %u %u %u %u %u %u %u %u %u %u\n",
        (uint64_t)i,(uint64_t)p->kind,p->end,p->width,(uint64_t)p->pieces,
        (uint64_t)p->checkpoints,(uint64_t)p->switches,(uint64_t)p->from_halt,
        v[WIN_YIELD],v[WIN_RESUME],v[WIN_SWITCH],v[WIN_SLEEP],v[WIN_WAKE],v[WIN_HALT],v[WIN_RETURN]);
}
