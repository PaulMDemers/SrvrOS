/* Reuse the assembly ABI, static stacks, IST setup and bounded PM timer
 * handshake. Only the peer build enables the coordinated protocol. */
#include "ap_probe.c"
#include "pro121_cpu.h"

__attribute__((used,section(".limine_requests")))
volatile struct limine_mp_request ap_probe_request={.id=LIMINE_MP_REQUEST_ID};
_Static_assert(offsetof(struct limine_mp_info,extra_argument)==24,"AP entry ABI");
_Static_assert(AP_PROBE_ROUNDS==32,"assembly command range");

static bool attempted, published, complete, qualified;
bool pro121_cpu_qualified(void) {
    return qualified && published && pro121_cpu_safe();
}
#ifdef PRO121_CPU_WAKE
#include "pro121_cpu_wake.inc"
#endif
static unsigned signature;
static uint64_t terminal[4], faults[4];

#ifdef PRO121_PEER_C3
#include "pro121_peer_c3.inc"
#define PRO_SLOT(id) slots[(id)-1]
#else
#define PRO_SLOT(id) slots[id]
#endif

#ifdef PRO121_ALL
#include "pro121_all.inc"
#endif

static bool inventory(void) {
    unsigned a,b,c,d;
    cpuid(0,&a,&b,&c,&d);
    if (a<1) return false;
#ifndef PRO121_CPU_FIXTURE
    if (a<11 || b!=0x756e6547 || d!=0x49656e69 || c!=0x6c65746e) return false;
#endif
    cpuid(1,&signature,&b,&c,&d);
    if (b>>24 || !(d&(1u<<9))) return false;
#ifdef PRO121_CPU_FIXTURE
    if (!(c>>31)) return false;
#else
    if (signature!=0x306d4 || c>>31 || !(d&32) || read64(0x1b)!=0xfee00900) return false;
    cpuid(11,&a,&b,&c,&d);
    if (a!=1 || b!=2 || c!=256 || d) return false;
    __asm__ volatile("cpuid":"=a"(a),"=b"(b),"=c"(c),"=d"(d):"a"(11),"c"(1));
    if (a!=4 || b!=4 || c!=513 || d) return false;
#endif
#ifdef PRO121_PEER_C3
    if (!peer_profile()) return false;
#endif
    struct limine_mp_response *r=ap_probe_request.response;
    if (!r || r->revision || r->flags || r->bsp_lapic_id || r->cpu_count!=4 || !r->cpus)
        return false;
    for (unsigned i=0;i<4;i++) {
        struct limine_mp_info *p=r->cpus[i];
        if (!p || p->lapic_id>=4 || info[p->lapic_id] || p->goto_address) return false;
        for (unsigned j=0;j<i;j++)
            if (r->cpus[j]->processor_id==p->processor_id) return false;
        info[p->lapic_id]=p;
    }
    return timer_reference_ready() && timer_delay_us(10);
}

/* No second publication or reuse, even on timeout. A terminal fault
 * can be recorded as a refusal. An unaccounted processor blocks USB. */
bool pro121_cpu_safe(void) {
    if (!attempted) return false;
#if defined(PRO121_CPU_WAKE) || defined(PRO121_ALL)
    if (!timer_clean) return false;
#endif
    if (!published) return true;
    if (!complete) return false;
    for (unsigned i=1;i<4;i++) {
        struct slot *s=&PRO_SLOT(i);
        if (get(&s->command)!=AP_PROBE_STOP || get(&s->state)!=terminal[i] ||
            get(&s->fault)!=faults[i] || get(&s->waits) ||
            get(&s->apic)!=i || get(&s->signature)!=signature) return false;
        if (terminal[i]==2 && !faults[i] && get(&s->ack)==AP_PROBE_STOP) continue;
        if (terminal[i]!=3 || !faults[i]) return false;
    }
    return true;
}

void pro121_cpu_run(bool correlated) {
    if (attempted) { complete=false; return; }
    attempted=true;
    if (!correlated || !inventory()) {
        console_printf("pro121-cpu: refused=1 correlated=%u published=0\n",(uint64_t)correlated);
        return;
    }
    for (unsigned i=1;i<4;i++) {
        prepare(&PRO_SLOT(i),false,0);
#ifdef PRO121_PEER_C3
        PRO_SLOT(i).c3_mode=PEER_MODE;
#elif defined(PRO121_CPU_PAIR)
#ifdef PRO121_CPU_FIXTURE
        if(i==1)slots[i].c3_mode=2;
#else
        if(i==1)slots[i].c3_mode=1;
#endif
#endif
        info[i]->extra_argument=(uintptr_t)&PRO_SLOT(i);
    }
    published=true;
    bool ok=true;
    for (unsigned i=1;i<4;i++) {
        struct slot *s=&PRO_SLOT(i);
        if (!wait_value(s,true,1,&startup[i],info[i],false) || get(&s->apic)!=i ||
            get(&s->signature)!=signature || get(&s->ack)) ok=false;
    }
    for (unsigned seq=1;ok && seq<=AP_PROBE_ROUNDS;seq++) {
        for (unsigned i=1;i<4;i++) {
            struct slot *s=&PRO_SLOT(i);
            if (!wait_value(s,false,seq,&max[i],NULL,true) || get(&s->state)!=1) {
                ok=false;
                break;
            }
            rounds[i]++;
        }
    }
#ifdef PRO121_ALL
    if (ok) ok=all_run();
#elif defined(PRO121_PEER_C3)
    if (ok) ok=peer_run();
#elif defined(PRO121_CPU_WAKE)
    if (ok) ok=wake_run();
#endif
    for (unsigned i=1;i<4;i++) put(&PRO_SLOT(i).command,AP_PROBE_STOP);
    for (unsigned i=1;i<4;i++) {
        struct slot *s=&PRO_SLOT(i);
        if (!wait_value(s,true,2,&retire[i],NULL,false)) ok=false;
        terminal[i]=get(&s->state);
        faults[i]=get(&s->fault);
    }
    complete=timer_delay_us(1000);
    ok=ok && pro121_cpu_safe();
    qualified=ok;
#if defined(PRO121_PEER_C3) && !defined(PRO121_ALL)
    peer_report();
#endif
    for (unsigned i=1;i<4;i++) {
        console_printf("pro121-ap: slot=%u id=%u signature=%u rounds=%u state=%u fault=%u ready_us=%u worst_us=%u stop_us=%u\n",
            (uint64_t)i,get(&PRO_SLOT(i).apic),get(&PRO_SLOT(i).signature),(uint64_t)rounds[i],
            terminal[i],faults[i],startup[i],max[i],retire[i]);
    }
    console_printf("pro121-cpu: v=1 bsp=0 signature=%u mask=15 limit_us=20000 pass=%u policy_writes=0\n",
                   (uint64_t)signature,(uint64_t)ok);
}
