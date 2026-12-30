/* Private eight-thread CPU power trial. Use the existing AP ABI, private
 * descriptors, static stacks and bounded mailbox waits. No AP runs C. */
#include "ap_probe.c"
_Static_assert(offsetof(struct limine_mp_info,extra_argument)==24,"AP entry");
_Static_assert(offsetof(struct slot,tsc_delta)==208 && offsetof(struct slot,c3_delta)==216,
               "Peer TSC and residency scratch");
enum { THREADS112=8 };
static struct slot peers[THREADS112];
static struct limine_mp_info *cpus112[THREADS112];
static uint64_t published112,ready112,started112,longest112;
static bool attempted112,native112,finished112;

static bool inventory112(bool native,unsigned *sig) {
    unsigned a,b,c,d;
    cpuid(1,sig,&b,&c,&d);
    if (b>>24 || !(d&(1u<<9)) || (c>>31)==native) return false;
    if (native) {
        /* CPU0 has already passed the model and power gates. */
        if (*sig!=0x40661 || read64(0x1b)!=0xfee00900) return false;
        cpuid(11,&a,&b,&c,&d);
        if (a!=1 || b!=2 || c!=256 || d) return false;
        __asm__ volatile("cpuid":"=a"(a),"=b"(b),"=c"(c),"=d"(d):"a"(11),"c"(1));
        if (b!=8 || c!=513 || d || a!=4) return false;
    }
    struct limine_mp_response *r=ap_probe_request.response;
    if (!r || r->revision || r->flags || r->bsp_lapic_id || r->cpu_count!=THREADS112 || !r->cpus)
        return false;
    for (unsigned i=0;i<THREADS112;i++) {
        struct limine_mp_info *p=r->cpus[i];
        if (!p || p->lapic_id>=THREADS112 || cpus112[p->lapic_id] || (p->lapic_id && p->goto_address)) return false;
        for (unsigned j=0;j<i;j++)
            if (r->cpus[j]->processor_id==p->processor_id) return false;
        cpus112[p->lapic_id]=p;
    }
    return timer_reference_ready() && timer_delay_us(10);
}

bool pro112_peers_end(void) {
    if (!attempted112) return true;
    if (finished112) return false;
    finished112=true;
    uint64_t sampled=0,stopped=0;
    for (unsigned i=1;i<THREADS112;i++) {
        if ((started112&(1u<<i)) && wait_value(&peers[i],false,2,&longest112,NULL,true))
            sampled|=1u<<i;
    }
    for (unsigned i=1;i<THREADS112;i++)
        if (published112&(1u<<i)) put(&peers[i].command,AP_PROBE_STOP);
    for (unsigned i=1;i<THREADS112;i++) {
        struct slot *s=&peers[i];
        if (!(published112&(1u<<i))) continue;
        if (wait_value(s,true,2,&longest112,NULL,false) && get(&s->ack)==AP_PROBE_STOP &&
            !get(&s->fault)) stopped|=1u<<i;
        console_printf("pro112-peer: id=%u waits=%u tsc=%u c6=%u fault=%u\n",
            (uint64_t)i,get(&s->waits),get(&s->tsc_delta),get(&s->c3_delta),get(&s->fault));
    }
    console_printf("pro112-peers: native=%u launched=%u ready=%u started=%u sampled=%u stopped=%u max_us=%u\n",
        (uint64_t)native112,published112,ready112,started112,sampled,stopped,longest112);
    return stopped==published112;
}

bool pro112_peers_begin(bool native) {
    if (attempted112) return false;
    attempted112=true;
    native112=native;
    unsigned sig;
    if (!inventory112(native,&sig)) return false;
    for (unsigned i=1;i<THREADS112;i++) {
        struct slot *s=&peers[i];
        prepare(s,native,0);
        cpus112[i]->extra_argument=(uintptr_t)s;
        published112|=1u<<i;
        if (!wait_value(s,true,1,&longest112,cpus112[i],false) || get(&s->apic)!=i ||
            get(&s->signature)!=sig || get(&s->ack)) return false;
        ready112|=1u<<i;
    }
    for (unsigned i=1;i<THREADS112;i++) {
        if (!wait_value(&peers[i],false,1,&longest112,NULL,true)) return false;
        started112|=1u<<i;
    }
    return true;
}

bool pro112_peers_rehearse(void) {
    unsigned a,b,c,d;
    cpuid(1,&a,&b,&c,&d);
    if (!(c>>31)) return true;
    bool ok=pro112_peers_begin(false);
    return pro112_peers_end() && ok;
}
