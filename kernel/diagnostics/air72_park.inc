/* Included in the private MP Home image only. APs touch static slots
 * under the retained loader mappings. Only the BSP runs the scheduler. */
#include "air72_park.h"
_Static_assert(offsetof(struct slot,edge_tsc)==248 && offsetof(struct slot,edge_core)==256 &&
               offsetof(struct slot,edge_attempts)==264,"parking assembly layout");
_Static_assert(AP_PROBE_ROUNDS==32,"first window starts at command 33");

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
            if((sample.attempts[i]!=0)!=(phase==1 || phase==2))return false;
        }
        windows[phase]=sample;
    }
    edges++;
    return true;
}

bool air72_park_edge(unsigned phase,bool end) {
    if(park_exchange(phase,end))return true;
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
    parking=true;
    /* Q35 has no radio. Exercise the entire mailbox protocol before the
     * expected adapter refusal. Never create native counter rows here. */
    if(admission.vm)for(unsigned i=0;i<4;i++)
        if(!air72_park_edge(i,false) || !air72_park_edge(i,true))return false;
    return true;
}

void air72_park_stop(void) {
    bool retired=ap_c3_stop();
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
