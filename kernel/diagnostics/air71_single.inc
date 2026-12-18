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

static bool prove_guard(struct slot **out,uint64_t *proof_us) {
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

    *out=s;
    *proof_us=proof;
    return true;
}

/* Only APIC 2 times the independent store. The optional sibling sleeps
 * on a different line until the BSP releases it or sends STOP on error. */
static bool guarded_round(struct slot *s,struct slot *peer,uint64_t cmd,uint64_t seq,
                          uint64_t proof,bool measure,unsigned *delivered) {
    uint64_t flags;
    __asm__ volatile("pushfq; popq %0":"=r"(flags)::"memory");
    if(flags&512)return false;
    uint64_t t=timer_monotonic_us();
    put(&s->command,cmd);
    if(!guard_signal(s,cmd,t,false) || get(&s->done)!=cmd-1)return false;
    if(peer) {
        put(&peer->command,256+seq);
        if(!guard_signal(peer,seq,t,false) || get(&peer->done)!=seq-1)return false;
    }
    uint64_t begin=timer_monotonic_us();
    if(!jt_arm())return false;
    uint64_t ticks=0,c3=0;
    if(admission.vm) {
        for(unsigned i=0;i<1000000 && !(JR(0x270)&JT_MASK);i++) {
            if(get(&s->done)!=cmd-1 || timer_monotonic_us()-begin>18000)break;
            __asm__ volatile("pause");
        }
    } else {
        /* MONITOR first, then recheck the store and IRQ to close both races.
         * ECX bit 0 breaks MWAIT on pending interrupts even with IF clear. */
        if(timer_monotonic_us()-t>1500)return false;
        if(measure) {
            ticks=single_tsc();
            c3=read64(0x3fc);
        }
        __asm__ volatile("monitor"::"a"(&s->done),"c"(0),"d"(0):"memory");
        if(get(&s->done)!=cmd-1 || (JR(0x270)&JT_MASK))return false;
        __asm__ volatile("mwait"::"a"(0x10),"c"(1):"memory");
        if(measure) {
            c3=read64(0x3fc)-c3;
            ticks=single_tsc()-ticks;
        }
    }
    bool backup=get(&s->done)!=cmd-1;
    bool pending=(JR(0x270)&0xffff0000u)==JT_MASK;
    uint64_t elapsed=timer_monotonic_us()-begin;
    if(peer)put(&peer->command,512+seq);
    bool drained=pending && jt_drain();
    if(drained)(*delivered)++;
    uint64_t ack_us=0;
    bool peer_ok=!peer || (guard_signal(peer,seq,t,true) &&
        wait_value(peer,false,512+seq,&ack_us,NULL,false) && get(&peer->deep_count)==seq &&
        (admission.vm || (get(&peer->config_before)==0x408 && get(&peer->config_after)==0x408 &&
                          get(&peer->tsc_delta) && get(&peer->c3_delta)<=get(&peer->tsc_delta))));
    bool finished=guard_signal(s,cmd,t,true);
    uint64_t guard=timer_monotonic_us()-t;
    bool ok=!backup && drained && finished && peer_ok && joint_irqs==cmd &&
            elapsed>=9000 && elapsed<=11000 && guard>=14500 && guard<=18000;
    if(measure) {
        ok=ok && (admission.vm || (ticks>=elapsed*1450 && ticks<=elapsed*1750 && c3<=ticks));
        console_printf("ap-cycle: n=%u sibling=%u elapsed_us=%u guard_us=%u pending=%u backup=%u drained=%u done=%u peer_ok=%u tsc=%u c3=%u pass=%u\n",
            cmd-33,(uint64_t)(peer!=NULL),elapsed,guard,(uint64_t)pending,(uint64_t)backup,
            (uint64_t)drained,(uint64_t)finished,(uint64_t)peer_ok,ticks,c3,(uint64_t)ok);
    } else {
        checkpoint("63 Wait ended, checking interrupt and backup");
        console_printf("ap-single: mode=%s proof_us=%u elapsed_us=%u guard_us=%u pending=%u backup=%u drained=%u done=%u\n",
            admission.vm?"vm-poll":"mwait-c3",proof,elapsed,guard,(uint64_t)pending,(uint64_t)backup,
            (uint64_t)drained,(uint64_t)finished);
    }
    return ok;
}

#ifdef SRVROS_AIR71_CYCLES
static bool core_cycles(unsigned *delivered) {
    struct slot *s=NULL,*peer=NULL;
    uint64_t proof;
    for(unsigned i=0;i<count;i++)if(info[i]->lapic_id==1)peer=&slots[i];
    if(!peer || (!admission.vm && !get(&peer->c3_cap)) || !prove_guard(&s,&proof))return false;
    console_printf("ap-cycles: mode=%s proof_us=%u rounds=32 core=0 guard=2\n",
                   admission.vm?"vm-poll":"mwait-c3",proof);
    checkpoint("62 Rounds 1-16, sibling in C1");
    if(!timer_delay_us(1000000))return false;
    for(unsigned n=1;n<=32;n++) {
        if(n==17)checkpoint("63 Rounds 17-32, both threads request C3");
        console_printf("ap-wait: round=%u of 32\n",(uint64_t)n);
        console_sync();
        if(!jt_quiet() || joint_irqs!=32+n ||
           !guarded_round(s,n>16?peer:NULL,33+n,n>16?n-16:0,proof,true,delivered))return false;
    }
    checkpoint("64 All 32 waits complete");
    return true;
}
#else
static bool single_wake(void) {
    struct slot *s=NULL;
    uint64_t proof;
    unsigned delivered=33;
    if(!prove_guard(&s,&proof))return false;
    checkpoint(admission.vm?"62 VM polling substitute":"62 One MWAIT, timer 10 ms, backup 16 ms");
    if(!timer_delay_us(1000000) || !jt_quiet())return false;
    return guarded_round(s,NULL,34,0,proof,false,&delivered);
}
#endif
