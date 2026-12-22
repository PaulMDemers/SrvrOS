/* Timing diagnostic only. No timer programming or frame pointers.
 * The control clock starts on worker entry only for an absent line probe.
 * A valid launch always retains its original time budget. */
enum { COOP_YIELDS=384, COOP_WAIT=1500, COOP_LEAD=600, COOP_LIMIT=3500 };
/* Vary the diagnostic workload before composition, independently of all
 * panel observations. Leave the first 16 moves at the original cadence. */
struct coop_stagger {
    long begin,last_start,end;
    unsigned yields;
};
static long coop_phase_delay(unsigned i) {
    static const unsigned order[]={0,4,2,6,1,5,3,7};
    return i<16?0:400*order[i%8];
}
/* Every sixth scripted move is a simulated release, including the last.
 * The UI owns the immutable canvas through the complete synchronous copy.
 * This is independent of worker completion. Never discard a final move. */
static bool coop_stop_move(unsigned i) { return i%6==5; }
static unsigned coop_gap_cap(unsigned i) { return coop_stop_move(i)?3072:768; }

/* Count notification time against the
 * same absolute budget. Allow up to 80 us for publishing the second read. */
static long coop_copy_delay(unsigned i,const struct glide_point *p,long target,long now) {
    long room=3200-coop_phase_delay(i);
    if(room>1600)room=1600;
    if(coop_stop_move(i))room=10000;
    if(p->line<157 || p->line>=1090 || p->begin<=0 || p->end<p->begin ||
       p->end-p->begin>50 || now<p->end || target<=0 || target>room)return 0;
    long age=now-p->begin;
    if(age>=target)return 0;
    return (target+80<room?target+80:room)-age;
}
static bool coop_wait_from(struct coop_stagger *s,long delay,long start,unsigned cap) {
    s->begin=s->end=start;
    if(s->begin<=0)return false;
    while(s->end-s->begin<delay && s->yields<cap) {
        s->last_start=s->end;
        srv_yield();
        s->yields++;
        s->end=srv_monotonic_us();
        if(s->end<s->last_start)return false;
    }
    return true;
}

struct coop_look {
    unsigned yields,first,last;
    long last_start;
    struct glide_point point;
};
struct dispatch_row {
    long due,entered;
    struct coop_look look[2];
};

static bool coop_measure(struct dispatch_row *r,const struct glide_point *p,long delay,
                         unsigned image,const unsigned *generation,const unsigned *stop) {
    long now=r->entered=srv_monotonic_us();
    bool control=p->line==-1;
    long base=control?now:p->begin;
    if(now<p->end || base<=0 || base>INT64_MAX-COOP_LIMIT || p->end<p->begin ||
       delay<=0 || delay>COOP_LIMIT)return false;
    r->due=base+delay;
    unsigned remaining=COOP_YIELDS;
    for(unsigned j=0;j<2;j++) {
        struct coop_look *o=&r->look[j];
        long target=r->due-(j?0:COOP_LEAD);
        /* Limit further dispatches. One yield may itself run past either
         * limit, so always recheck the absolute deadline before sampling. */
        while(now<target && now-r->entered<COOP_WAIT && remaining && life_state(generation)==image) {
            if(life_state(stop))return false;
            o->last_start=now;
            srv_yield();
            o->yields++;
            remaining--;
            long next=srv_monotonic_us();
            if(next<now)return false;
            now=next;
        }
        if(life_state(stop))return false;
        o->first=life_state(generation);
        if(o->first!=image || now>base+COOP_LIMIT) {
            o->point=(struct glide_point){now,-2,now};
        } else {
            o->point=glide_sample();
        }
        o->last=life_state(generation);
        if(o->point.begin<now || o->point.end<o->point.begin)return false;
        now=o->point.end;
        if(o->last!=image || now>=r->due || now-r->entered>=COOP_WAIT || !remaining || o->point.line==-2)break;
        if(!control && (o->point.line<157 || o->point.line>=1090 ||
                       o->point.end-o->point.begin>50 || p->end-p->begin>50))break;
    }
    return true;
}

static void coop_log(unsigned i,const struct dispatch_row *r) {
    const struct coop_look *a=r->look,*b=a+1;
    desk_log("pro121-coop: %u %ld %ld %u %u %ld %ld %ld %u %u %u %ld %ld %ld %u %ld %ld\n",
        i,r->due,r->entered,a->yields,a->first,a->point.begin,a->point.line,a->point.end,a->last,
        b->yields,b->first,b->point.begin,b->point.line,b->point.end,b->last,
        a->last_start,b->last_start);
}
