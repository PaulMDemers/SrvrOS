/* Included in the private MP Home image only. APs touch static slots
 * under the retained loader mappings. Only the BSP runs the scheduler. */
#include "air72_park.h"
_Static_assert(offsetof(struct slot,edge_tsc)==248 && offsetof(struct slot,edge_core)==256 &&
               offsetof(struct slot,edge_attempts)==264,"parking assembly layout");
_Static_assert(AP_PROBE_ROUNDS==32,"first window starts at command 33");

#ifdef SRVROS_AIR72_IDLE
#include "air72_guard.inc"
#endif
struct park_sample { uint64_t tsc,core,attempts[3]; };
static struct park_sample start_sample,windows[4];
static unsigned edges;
static bool parking;

static bool park_exchange(unsigned phase,bool end) {
    if(!parking || !owner_pending || count!=3 || phase>=4 || edges!=phase*2+end ||
       (!admission.vm && read64(0xe2)!=coord_config))return false;
    struct park_sample sample={0};
    for(unsigned i=0;i<count;i++) {
        struct slot *s=&slots[i];
        if(!wait_value(s,false,33+edges,&max[i],NULL,true) ||
           get(&s->state)!=1 || get(&s->fault))return false;
        /* The AP latches all counters before publishing its acknowledgement.
         * APICs 2 and 3 share one core. Count its residency once. */
        unsigned id=info[i]->lapic_id;
        if(id==2) {
            sample.tsc=get(&s->edge_tsc);
            sample.core=get(&s->edge_core);
        }
        sample.attempts[id-1]=get(&s->edge_attempts);
    }
    if(!end)start_sample=sample;
    else if(!admission.vm) {
        if(sample.tsc<=start_sample.tsc || sample.core<start_sample.core)return false;
        sample.tsc-=start_sample.tsc;
        sample.core-=start_sample.core;
        if(sample.core>sample.tsc)return false;
        for(unsigned i=0;i<3;i++) {
            if(sample.attempts[i]<start_sample.attempts[i])return false;
            sample.attempts[i]-=start_sample.attempts[i];
#ifdef SRVROS_AIR72_IDLE
            if(!sample.attempts[i])return false;
#else
            if((sample.attempts[i]!=0)!=(phase==1 || phase==2))return false;
#endif
        }
        windows[phase]=sample;
    }
    edges++;
    return true;
}

bool air72_park_edge(unsigned phase,bool end) {
#ifdef SRVROS_AIR72_IDLE
    if(guard.passed && park_exchange(phase,end) &&
       (admission.vm || air72_idle_edge(phase,end)))return true;
    air72_idle_cancel();
#else
    if(park_exchange(phase,end))return true;
#endif
    parking=false;
    ap_c3_cancel(); /* Release all monitored lines, including late peers. */
    return false;
}

static bool park_ready(void) {
    for(unsigned i=0;i<count;i++) {
        struct slot *s=&slots[i];
        if(rounds[i]!=AP_PROBE_ROUNDS || get(&s->state)!=1 || get(&s->fault) ||
           (!admission.vm && (!get(&s->waits) || !get(&s->c3_cap))))return false;
    }
#ifdef SRVROS_AIR72_IDLE
    if(!guard_prove())return false;
#endif
    parking=true;
    /* Q35 has no radio. Exercise the entire mailbox protocol before the
     * expected adapter refusal. Never create native counter rows here. */
    if(admission.vm)for(unsigned i=0;i<4;i++)
        if(!air72_park_edge(i,false) || !air72_park_edge(i,true))return false;
    return true;
}

void air72_park_stop(void) {
#ifdef SRVROS_AIR72_IDLE
    air72_idle_cancel();
#endif
    bool retired=ap_c3_stop();
#ifdef SRVROS_AIR72_IDLE
    console_printf("air72-guard: mode=%s dry_us=%u rounds=%u peak_us=%u total_us=%u early=%u fired=%u passed=%u\n",
        admission.vm?"vm":"native",guard.dry,guard.rounds,guard.peak,guard.elapsed,guard.early,
        guard.fires,(uint64_t)guard.passed);
    if(!admission.vm)air72_idle_report();
#endif
    bool ok=parking && edges==8 && retired && !coord_fault &&
        (admission.vm || read64(0xe2)==coord_config);
    parking=false;
    if(ok && !admission.vm)for(unsigned i=0;i<4;i++) {
        const struct park_sample *w=&windows[i];
        console_printf("air72-park: phase=%u apic=2 tsc=%u c3=%u attempts=%u,%u,%u\n",
            (uint64_t)i,w->tsc,w->core,w->attempts[0],w->attempts[1],w->attempts[2]);
    }
    console_printf("air72-park: mode=%s edges=%u config=%u complete=%u\n",
        admission.vm?"vm":"native",(uint64_t)edges,coord_config,(uint64_t)ok);
}
