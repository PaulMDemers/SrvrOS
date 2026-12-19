/* Automatic trial, one CPU. Record only. Evaluate alternate budgets after
 * the desktop has exited. Never yield or adjust a real deadline here. */
enum { BUDGET_POINTS=8192, BUDGET_PIECES=4352, CALLER_CAP=24 };
struct budget_piece {
    uint64_t start,end,previous;
    unsigned first,limit,kind;
    bool yielded;
};
static struct {
    uint64_t points[BUDGET_POINTS];
    struct budget_piece pieces[BUDGET_PIECES];
    unsigned used,first,count;
    bool invalid;
} budget;
static struct {
    struct { unsigned tag,count; } sites[CALLER_CAP];
    unsigned count;
    bool full;
} callers;

static void record_caller(unsigned tag) {
    for(unsigned i=0;i<callers.count;i++) {
        if(callers.sites[i].tag==tag) {callers.sites[i].count++;return;}
    }
    if(callers.count==CALLER_CAP) {callers.full=true;return;}
    callers.sites[callers.count].tag=tag;
    callers.sites[callers.count++].count=1;
}

static void budget_point(uint64_t now) {
    if(budget.used==BUDGET_POINTS) {budget.invalid=true;return;}
    budget.points[budget.used++]=now;
}
static void budget_finish(unsigned kind,uint64_t start,uint64_t end,bool yielded) {
    if(budget.count==BUDGET_PIECES) {budget.invalid=true;return;}
    unsigned n=tick_audit.count;
    uint64_t prev=n?tick_audit.samples[n-1].entry:0;
    budget.pieces[budget.count++]=(struct budget_piece){start,end,prev,budget.first,budget.used,kind,yielded};
}
struct budget_result { uint64_t cuts,peak,copy_peak,overlap,delay; };
static struct budget_result budget_simulate(uint64_t threshold,uint64_t period) {
    struct budget_result r={0};
    for(unsigned i=0;i<budget.count;i++) {
        const struct budget_piece *p=&budget.pieces[i];
        uint64_t last=p->start,prior=last,due=p->previous+period;
        for(unsigned j=p->first;j<=p->limit;j++) {
            bool final=j==p->limit;
            uint64_t at=final?p->end:budget.points[j];
            if(at<=prior || at>p->end)budget.invalid=true;
            prior=at;
            if(!final && at-last<threshold)continue;
            if(!final)r.cuts++;
            if(at-last>r.peak)r.peak=at-last;
            if(p->kind==WIN_COPY && at-last>r.copy_peak)r.copy_peak=at-last;
            if(p->previous && last<due && due<=at) {
                r.overlap++;
                if(at-due>r.delay)r.delay=at-due;
            }
            last=at;
        }
    }
    return r;
}
static void budget_report(void) {
    for(unsigned i=0;i<callers.count;i++)
        console_printf("pro121-site: %u %u\n",(uint64_t)callers.sites[i].tag,(uint64_t)callers.sites[i].count);
    const struct tick_anchor *a=&tick_audit.begin,*b=&tick_audit.end;
    uint64_t elapsed=b->pm_us-a->pm_us;
    uint64_t cycles=(b->before-a->before)/2+(b->after-a->after)/2;
    if(b->pm_us<=a->pm_us || !cycles || cycles>UINT64_MAX/10000 || windows.dropped)
        budget.invalid=true;
    static const unsigned limits[]={4000,2000,1000,500,250,125,50};
    for(unsigned i=0;i<sizeof limits/sizeof limits[0] && !budget.invalid;i++) {
        struct budget_result r=budget_simulate(cycles*limits[i]/elapsed,cycles*10000/elapsed);
        console_printf("pro121-sim: %u %u %u %u %u %u\n",(uint64_t)limits[i],r.cuts,r.peak,r.copy_peak,r.overlap,r.delay);
    }
    console_printf("pro121-budget: v=1 valid=%u points=%u pieces=%u sites=%u\n",
        (uint64_t)(!budget.invalid && !callers.full),(uint64_t)budget.used,
        (uint64_t)budget.count,(uint64_t)callers.count);
}
