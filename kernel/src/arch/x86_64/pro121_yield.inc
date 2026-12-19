/* Sample only the original I/O yield, from just before STI to just after
 * CLI. The mark lives on the yielding thread's stack across switches. */
enum { YIELD_CAP=4096 };
static struct {
    struct {
        uint64_t start,cycles,dispatches,switches,ticks;
        unsigned tag,kind;
    } rows[YIELD_CAP];
    unsigned count;
    bool invalid;
} costs;

struct yield_mark pro121_yield_begin(void) {
    if(!jitter_enabled() || !jitter_masked())return (struct yield_mark){0};
    struct yield_mark m={0,jitter.epoch,windows.totals[WIN_SWITCH],tick_audit.count};
    m.start=tick_stamp();
    return m;
}
static void yield_record(struct yield_mark m,unsigned tag,unsigned kind,uint64_t end) {
    if(costs.count>=YIELD_CAP || end<=m.start || m.epoch>jitter.epoch ||
       m.switches>windows.totals[WIN_SWITCH] || m.ticks>tick_audit.count) {
        costs.invalid=true;
        return;
    }
    unsigned i=costs.count++;
    costs.rows[i].start=m.start;
    costs.rows[i].cycles=end-m.start;
    costs.rows[i].dispatches=jitter.epoch-m.epoch;
    costs.rows[i].switches=windows.totals[WIN_SWITCH]-m.switches;
    costs.rows[i].ticks=tick_audit.count-m.ticks;
    costs.rows[i].tag=tag;
    costs.rows[i].kind=kind;
}
void pro121_yield_end(struct yield_mark m,unsigned tag,unsigned kind) {
    uint64_t end=tick_stamp();
    if(m.start && jitter_enabled() && jitter_masked())yield_record(m,tag,kind,end);
}

/* Replay graphics pieces only. A final checkpoint that already yielded
 * cannot create another opportunity. Preserve all original boundaries. */
struct graphics_cost {
    uint64_t work,extra,peak,overlap,delay,points,existing,pieces;
};
static void graphics_replay(struct graphics_cost *g,const struct budget_piece *p,
                            uint64_t threshold,uint64_t period) {
    g->pieces++;
    g->work+=p->end-p->start;
    g->points+=p->limit-p->first;
    g->existing+=p->yielded;
    uint64_t last=p->start,due=p->previous+period;
    for(unsigned j=p->first;j<=p->limit;j++) {
        bool final=j==p->limit;
        uint64_t at=final?p->end:budget.points[j];
        if(!final && (at-last<threshold || (p->yielded && j+1==p->limit)))continue;
        if(!final)g->extra++;
        if(at-last>g->peak)g->peak=at-last;
        if(p->previous && last<due && due<=at) {
            g->overlap++;
            if(at-due>g->delay)g->delay=at-due;
        }
        last=at;
    }
}
#ifdef SRVROS_PRO121_FB250
/* Preserve individual intervals within the existing 128 KiB exit log.
 * Encode only after collection ends. Each character holds five data bits
 * and a continuation bit. Index each group for loss detection. */
static unsigned pack_number(char *out,uint64_t value) {
    static const char alphabet[]="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    unsigned n=0;
    do {
        out[n++]=alphabet[(value&31u)|(value>=32?32u:0u)];
        value>>=5;
    } while(value);
    return n;
}
static void packed_yields(void) {
    uint64_t previous=0;
    unsigned last_tag=0;
    for(unsigned i=0;i<costs.count;) {
        char line[4*7*13+1];
        unsigned first=i,n=0;
        for(;i<costs.count && i<first+4;i++) {
            const __typeof__(costs.rows[0]) *r=&costs.rows[i];
            n+=pack_number(line+n,r->tag==last_tag?0:r->tag);
            n+=pack_number(line+n,r->kind);
            n+=pack_number(line+n,r->start-previous);
            n+=pack_number(line+n,r->cycles);
            n+=pack_number(line+n,r->dispatches);
            n+=pack_number(line+n,r->switches);
            n+=pack_number(line+n,r->ticks);
            last_tag=r->tag;
            previous=r->start+r->cycles;
        }
        line[n]=0;
        console_printf("pro121-y: %u %s\n",(uint64_t)first,line);
    }
}
#endif
static void yield_report(void) {
    bool ok=!budget.invalid && !costs.invalid && costs.count==windows.totals[WIN_YIELD] &&
        costs.count==windows.totals[WIN_RESUME];
    console_printf("pro121-cost: v=1 valid=%u count=%u budget_us=250\n",(uint64_t)ok,(uint64_t)costs.count);
    if(!ok)return;
#ifdef SRVROS_PRO121_FB250
    packed_yields();
#else
    for(unsigned i=0;i<costs.count;i++) {
        console_printf("pro121-yield: %u %u %u %u %u %u %u %u\n",(uint64_t)i,
            (uint64_t)costs.rows[i].tag,(uint64_t)costs.rows[i].kind,costs.rows[i].start,
            costs.rows[i].cycles,costs.rows[i].dispatches,costs.rows[i].switches,costs.rows[i].ticks);
    }
#endif
    const struct tick_anchor *a=&tick_audit.begin,*b=&tick_audit.end;
    uint64_t elapsed=b->pm_us-a->pm_us;
    uint64_t cycles=(b->before-a->before)/2+(b->after-a->after)/2;
    struct graphics_cost groups[WIN_COPY+1]={0};
    for(unsigned i=0;i<budget.count;i++) {
        const struct budget_piece *p=&budget.pieces[i];
        graphics_replay(&groups[p->kind],p,cycles*250/elapsed,cycles*10000/elapsed);
    }
    for(unsigned i=1;i<=WIN_COPY;i++) {
        const struct graphics_cost *g=&groups[i];
        console_printf("pro121-g250: %u %u %u %u %u %u %u %u %u\n",(uint64_t)i,g->pieces,
            g->points,g->existing,g->work,g->extra,g->peak,g->overlap,g->delay);
    }
}
