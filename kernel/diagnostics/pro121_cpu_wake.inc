/* Only in the standalone Pro CPU0 diagnostic. The APIC 2 store loop is
 * shared with the Air single-wake probe. No device IRQs or workers yet. */
#include "air71_mwait_caps.inc"
static void checkpoint(const char *label) {
    console_printf("pro121-step: %s\n",label);
    console_sync();
}
#define SRVROS_AIR71_AP_TIMER
#include "air71_private_timer.inc"
#undef SRVROS_AIR71_AP_TIMER

_Static_assert(offsetof(struct slot,done)==184 && offsetof(struct slot,early)==200 &&
               offsetof(struct slot,tsc_delta)==208,"watchdog assembly layout");
static bool timer_clean=true;
bool pro121_lapic_ready;
bool lapic_init(void);

static bool guarded_signal(struct slot *s,unsigned cmd,uint64_t start,bool done) {
    for(unsigned i=0;i<1000000;i++) {
        uint64_t us=timer_monotonic_us()-start;
        if(us>(done?20000:1000) || get(&s->fault) || get(&s->state)!=1 || get(&s->early))
            return false;
        uint64_t seen=get(done?&s->done:&s->armed);
        if(seen==cmd)return !get(&s->early);
        if(seen!=(cmd==33?0:cmd-1))return false;
        __asm__ volatile("pause");
    }
    return false;
}

#ifdef PRO121_CPU_CYCLES
/* Commands 34..65 use the existing AP watchdog range. Defer console
 * traffic until the timer is restored, including on partial failure. */
struct wake_sample {
    uint64_t elapsed,pending,fired,finish,irq,tsc,c3;
};
static struct wake_sample samples[33];
static unsigned recorded;
#ifdef PRO121_CPU_PAIR
static struct { uint64_t tsc,c3; } sibling[33];

static bool sibling_arm(unsigned seq,uint64_t start) {
    struct slot *p=&slots[1];
    if(get(&p->apic)!=1 || get(&p->state)!=1 || get(&p->fault) || get(&p->early) ||
       get(&p->ack)!=(seq==1?32:511+seq) || get(&p->done)!=seq-1 ||
       get(&p->armed)!=seq-1 || get(&p->deep_count)!=seq-1 ||
       (!admission.vm && get(&p->c3_cap)!=1))return false;
    put(&p->command,256+seq);
    return guarded_signal(p,seq,start,false) && get(&p->done)==seq-1;
}

static bool sibling_finish(unsigned seq,uint64_t start) {
    struct slot *p=&slots[1];
    if(!guarded_signal(p,seq,start,true))return false;
    for(unsigned i=0;i<1000000;i++) {
        if(timer_monotonic_us()-start>20000 || get(&p->fault) ||
           get(&p->state)!=1 || get(&p->early))return false;
        uint64_t ack=get(&p->ack);
        if(ack==512+seq) {
            uint64_t t=get(&p->tsc_delta),c=get(&p->c3_delta);
            sibling[seq].tsc=t;
            sibling[seq].c3=c;
            return get(&p->deep_count)==seq && get(&p->armed)==seq &&
                   (admission.vm ? (!t && !c) :
                    (get(&p->config_before)==0x408 && get(&p->config_after)==0x408 &&
                     t>=samples[seq].tsc && t<=54000000 && c<=t));
        }
        if(ack!=(seq==1?32:511+seq))return false;
        __asm__ volatile("pause");
    }
    return false;
}
#endif
#ifdef PRO121_RTC
#include "pro121_rtc.inc"
#define LAST_WAKE 34
#define WAKE_MASK RTC_IRR
#else
#define LAST_WAKE 65
#endif
#else
#define LAST_WAKE 35
#endif

#ifndef WAKE_MASK
#define WAKE_MASK JT_MASK
#endif
static bool wake_round(struct slot *s,unsigned cmd,uint64_t cycles,uint64_t us) {
    bool dry=cmd==33;
#ifdef PRO121_CPU_CYCLES
    bool store=false;
    struct wake_sample *row=&samples[cmd-33];
#else
    bool store=cmd==34;
#endif
    unsigned prior=dry?0:cmd-1;
    uint64_t flags;
    __asm__ volatile("pushfq; popq %0":"=r"(flags)::"memory");
    if((flags&512) || !jt_quiet() || get(&s->armed)!=prior || get(&s->done)!=prior ||
       get(&s->ack)!=32 || get(&s->apic)!=2 || get(&s->early) || !air_mwait_caps())return false;
    put(&s->tsc_delta,cycles*(store?3000:16000)/us);
    uint64_t start=timer_monotonic_us();
    put(&s->command,cmd);
    if(!guarded_signal(s,cmd,start,false) || get(&s->done)!=prior)return false;
    uint64_t elapsed=0,pending=0,fired=0;
    if(!dry) {
#ifdef PRO121_CPU_PAIR
        unsigned seq=cmd-33;
        if(!sibling_arm(seq,start))return false;
#endif
        uint64_t begin=timer_monotonic_us();
#ifdef PRO121_RTC
        if(!rtc_start_wait(begin) || timer_monotonic_us()-start>1500)return false;
#else
        if(!jt_arm() || timer_monotonic_us()-start>1500)return false;
#endif
#ifdef PRO121_CPU_FIXTURE
        for(unsigned i=0;i<1000000;i++) {
            if(get(&s->done)!=prior || (JR(0x270)&WAKE_MASK) ||
               timer_monotonic_us()-start>18000)break;
            __asm__ volatile("pause");
        }
#else
#ifdef PRO121_CPU_CYCLES
        uint64_t t=air_mwait_tsc(),core=read64(0x3fc);
#endif
        /* Break on pending interrupts with IF clear. Recheck both sources
         * after MONITOR so the sole backup store cannot be lost. */
        __asm__ volatile("monitor"::"a"(&s->done),"c"(0),"d"(0):"memory");
        if(get(&s->done)!=prior || (JR(0x270)&0xffff0000u))return false;
        __asm__ volatile("mwait"::"a"(0x10),"c"(1):"memory");
#endif
        pending=(JR(0x270)&0xffff0000u)==WAKE_MASK;
        fired=get(&s->done)==cmd;
#if defined(PRO121_CPU_CYCLES) && !defined(PRO121_CPU_FIXTURE)
        row->c3=read64(0x3fc)-core;
        row->tsc=air_mwait_tsc()-t;
#endif
        elapsed=timer_monotonic_us()-begin;
#ifdef PRO121_CPU_PAIR
        /* Never wait for an IRQ drain or watchdog completion to release AP1. */
        bool waiting=get(&slots[1].done)==seq-1;
        put(&slots[1].command,512+seq);
#endif
        if(store && fired && !pending) {
            /* The independent timer still has to arrive and drain. */
            for(unsigned i=0;i<1000000 && !(JR(0x270)&JT_MASK);i++)
                if(timer_monotonic_us()-begin>12000)break;
        }
#ifdef PRO121_RTC
        if(!pending || !rtc_consume(begin+elapsed))return false;
#else
        if(!(JR(0x270)&JT_MASK) || !jt_drain())return false;
#endif
#ifdef PRO121_CPU_PAIR
        if(!waiting || !sibling_finish(seq,start))return false;
#endif
    }
    if(!guarded_signal(s,cmd,start,true))return false;
    uint64_t guard=timer_monotonic_us()-start;
#ifdef PRO121_CPU_CYCLES
    row->elapsed=elapsed;
    row->pending=pending;
    row->fired=fired;
    row->finish=guard;
    row->irq=joint_irqs;
    recorded++;
    if(!dry && !admission.vm && (row->tsc<elapsed*2500 || row->tsc>elapsed*2900 ||
       row->c3>row->tsc))return false;
#else
    console_printf("pro121-cpu-wake-row: cmd=%u elapsed=%u pending=%u fired=%u finish=%u irq=%u\n",
                   (uint64_t)cmd,elapsed,pending,fired,guard,joint_irqs);
#endif
#ifdef PRO121_RTC
    return jt_quiet() && rtc_stopped() && air_mwait_caps() && guard>=14500 && guard<=18000 &&
           (dry || (pending && !fired && elapsed>=4000 && elapsed<=12000));
#else
    if(!jt_quiet() || joint_irqs!=cmd-32 || !air_mwait_caps())return false;
    if(store)return fired && !pending && elapsed>=2000 && elapsed<=4000 && guard>=9000 && guard<=12000;
    return guard>=14500 && guard<=18000 && (dry || (pending && !fired && elapsed>=9000 && elapsed<=11000));
#endif
}

static bool wake_run(void) {
    admission.vm=false;
#ifdef PRO121_CPU_FIXTURE
    admission.vm=true;
#endif
    /* The caller repeats STOP and verifies
     * all terminal slots on every exit, including a partial retirement. */
    for(unsigned id=1;id<=3;id+=2) {
#ifdef PRO121_CPU_PAIR
        if(id==1)continue;
#endif
        struct slot *peer=&slots[id];
        put(&peer->command,AP_PROBE_STOP);
        if(!wait_value(peer,true,2,&retire[id],NULL,false) ||
           get(&peer->ack)!=AP_PROBE_STOP || get(&peer->fault))return false;
    }
    struct slot *s=&slots[2];
    unsigned a,b,c,d;
    cpuid(5,&a,&b,&c,&d);
    if(!admission.vm && (a!=64 || b!=64 || c!=3 || d!=0x11142120))return false;
    if(!air_mwait_caps() || read64(0x1b)!=0xfee00900 || !(pro121_lapic_ready=lapic_init()))return false;
    checkpoint("CPU0 timer check with APIC 2 backup");
    uint64_t t=timer_monotonic_us(),cycles=air_mwait_tsc();
    if(!timer_delay_us(5000))return false;
    cycles=air_mwait_tsc()-cycles;
    uint64_t us=timer_monotonic_us()-t;
    if(us<5000 || us>7000 || cycles<us*100 || cycles>us*5000 ||
       (!admission.vm && (cycles<us*2600 || cycles>us*2800)))return false;
    bool ok=jt_prove() && joint_irqs==1;
    for(unsigned cmd=33;ok && cmd<=LAST_WAKE;cmd++) {
#ifdef PRO121_RTC
        if(cmd==34 && !rtc_prepare()) { ok=false; break; }
#endif
        ok=wake_round(s,cmd,cycles,us);
    }
#ifdef PRO121_CPU_PAIR
    /* Covers pre-entry refusal after MONITOR and incomplete handshakes. */
    put(&slots[1].command,AP_PROBE_STOP);
#endif
#ifdef PRO121_RTC
    if(ok)ok=rtc_edge(&backstop.post) && allidle_rtc_irqs==4 && rtc_stopped();
    backstop.clean=rtc_release();
#endif
    timer_clean=jt_restore();
#ifdef PRO121_RTC
    timer_clean=timer_clean && backstop.clean;
    rtc_report();
#endif
#ifdef PRO121_CPU_CYCLES
    for(unsigned i=0;i<recorded;i++) {
        const struct wake_sample *r=&samples[i];
        console_printf("pro121-cpu-wake-row: cmd=%u elapsed=%u pending=%u fired=%u finish=%u irq=%u tsc=%u c3=%u\n",
            (uint64_t)i+33,r->elapsed,r->pending,r->fired,r->finish,r->irq,r->tsc,r->c3);
    }
#ifdef PRO121_RTC
    ok=ok && recorded==2 && joint_irqs==1;
#else
    ok=ok && recorded==33 && joint_irqs==33;
#endif
#ifdef PRO121_CPU_PAIR
    for(unsigned seq=1;seq<recorded;seq++)
        console_printf("pro121-cpu-wake-peer: seq=%u tsc=%u c3=%u\n",
                       (uint64_t)seq,sibling[seq].tsc,sibling[seq].c3);
    console_printf("pro121-cpu-wake-pair: id=%u armed=%u done=%u waits=%u early=%u\n",
        get(&slots[1].apic),get(&slots[1].armed),get(&slots[1].done),
        get(&slots[1].deep_count),get(&slots[1].early));
#endif
#endif
    if(!ok)console_printf("pro121-step: failed armed=%u done=%u early=%u delivered=%u pending=%u\n",
        get(&s->armed),get(&s->done),get(&s->early),joint_irqs,(uint64_t)JR(0x270));
    console_printf("pro121-cpu-wake: synthetic=%u period=%u restored=%u pass=%u\n",
        (uint64_t)admission.vm,(uint64_t)jt.period,(uint64_t)timer_clean,(uint64_t)(ok && timer_clean));
    return ok && timer_clean;
}
