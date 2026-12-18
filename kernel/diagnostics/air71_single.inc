/* Isolated BSP wake. APIC 2 remains active on the other core. Its only
 * timed action is a store to the monitored slot, even after a timer wake.
 * No IRQ handler, scheduler tick or device is needed for that backstop. */
_Static_assert(offsetof(struct slot,done)==184 && offsetof(struct slot,early)==200 &&
               offsetof(struct slot,tsc_delta)==208,"watchdog mailbox layout");

static bool single_caps(void) {
    if(admission.vm)return true; /* Polling substitute, never executes MWAIT. */
    unsigned a,b,c,d;
    cpuid(5,&a,&b,&c,&d);
    if(a!=64 || b!=64 || (c&3)!=3 || !((d>>8)&15))return false;
    cpuid(6,&a,&b,&c,&d);
    if(!(a&4))return false; /* Always-running APIC timer */
    cpuid(0x80000000,&a,&b,&c,&d);
    if(a<0x80000007)return false;
    cpuid(0x80000007,&a,&b,&c,&d);
    return (d&256) && (read64(0x1a0)&(1ull<<18)) && read64(0xe2)==0x408;
}

static uint64_t single_tsc(void) {
    unsigned lo,hi;
    __asm__ volatile("lfence; rdtsc":"=a"(lo),"=d"(hi)::"memory");
    return ((uint64_t)hi<<32)|lo;
}

static bool guard_signal(struct slot *s,uint64_t cmd,uint64_t start,bool done) {
    for(unsigned i=0;i<1000000;i++) {
        uint64_t now=timer_monotonic_us();
        if(now-start>(done?20000:1000) || get(&s->fault) || get(&s->state)!=1)return false;
        if(get(done?&s->done:&s->armed)==cmd)return !get(&s->early);
        __asm__ volatile("pause");
    }
    return false;
}

static bool single_wake(void) {
    struct slot *s=NULL;
    for(unsigned i=0;i<count;i++)if(info[i]->lapic_id==2)s=&slots[i];
    checkpoint("61 Checking backup wake on APIC 2");
    if(!s || !single_caps() || !jt_quiet() || joint_irqs!=33 ||
       get(&s->ack)!=32 || get(&s->armed) || get(&s->done))return false;
    uint64_t t=timer_monotonic_us(),cycles=single_tsc();
    if(!timer_delay_us(5000))return false;
    cycles=single_tsc()-cycles;
    uint64_t us=timer_monotonic_us()-t;
    if(us<5000 || us>7000 || cycles<us*100 || cycles>us*5000 ||
       (!admission.vm && (cycles<us*1500 || cycles>us*1700)))return false;
    put(&s->tsc_delta,cycles*16000/us);
    t=timer_monotonic_us();
    put(&s->command,33);
    if(!guard_signal(s,33,t,false) || !guard_signal(s,33,t,true))return false;
    uint64_t proof=timer_monotonic_us()-t;
    if(proof<14500 || proof>18000)return false;

    checkpoint(admission.vm?"62 VM polling substitute":"62 One MWAIT, timer 10 ms, backup 16 ms");
    if(!timer_delay_us(1000000) || !jt_quiet())return false;
    uint64_t flags;
    __asm__ volatile("pushfq; popq %0":"=r"(flags)::"memory");
    if(flags&512)return false;
    t=timer_monotonic_us();
    put(&s->command,34);
    if(!guard_signal(s,34,t,false) || get(&s->done)!=33)return false;
    uint64_t begin=timer_monotonic_us();
    if(!jt_arm())return false;
    if(admission.vm) {
        for(unsigned i=0;i<1000000 && !(JR(0x270)&JT_MASK);i++) {
            if(get(&s->done)!=33 || timer_monotonic_us()-begin>18000)break;
            __asm__ volatile("pause");
        }
    } else {
        /* MONITOR first, then recheck the store and IRQ to close both races.
         * ECX bit 0 breaks MWAIT on pending interrupts even with IF clear. */
        if(timer_monotonic_us()-t>1500)return false;
        __asm__ volatile("monitor"::"a"(&s->done),"c"(0),"d"(0):"memory");
        if(get(&s->done)!=33 || (JR(0x270)&JT_MASK))return false;
        __asm__ volatile("mwait"::"a"(0x10),"c"(1):"memory");
    }
    bool backup=get(&s->done)!=33;
    bool pending=(JR(0x270)&0xffff0000u)==JT_MASK;
    uint64_t elapsed=timer_monotonic_us()-begin;
    bool drained=pending && jt_drain();
    bool finished=guard_signal(s,34,t,true);
    uint64_t guard=timer_monotonic_us()-t;
    checkpoint("63 Wait ended, checking interrupt and backup");
    console_printf("ap-single: mode=%s proof_us=%u elapsed_us=%u guard_us=%u pending=%u backup=%u drained=%u done=%u\n",
        admission.vm?"vm-poll":"mwait-c3",proof,elapsed,guard,(uint64_t)pending,(uint64_t)backup,
        (uint64_t)drained,(uint64_t)finished);
    return !backup && drained && finished && joint_irqs==34 && elapsed>=9000 && elapsed<=11000 &&
           guard>=14500 && guard<=18000;
}
