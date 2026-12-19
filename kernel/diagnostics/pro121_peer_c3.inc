/* Only included in the dedicated Pro peer image. The bootstrap CPU
 * remains the independent release writer, with no scheduler/USB running. */
#ifdef PRO121_CPU_FIXTURE
#define PEER_MODE 2
#else
#define PEER_MODE 1
#endif

static bool peer_profile(void) {
#ifndef PRO121_CPU_FIXTURE
    unsigned a,b,c,d;
    cpuid(1,&a,&b,&c,&d);
    if (!(c&8) || !(d&32) || !(read64(0x1a0)&(1ull<<18))) return false;
    cpuid(5,&a,&b,&c,&d);
    if (a!=64 || b!=64 || c!=3 || d!=0x11142120) return false;
    cpuid(0x80000000,&a,&b,&c,&d);
    if (a<0x80000007) return false;
    cpuid(0x80000007,&a,&b,&c,&d);
    if (!(d&256) || read64(0xe2)!=0x408) return false;
#endif
    return true;
}

#ifndef PRO121_ALL
static bool peer_hold(uint64_t start) {
    uint64_t begin=timer_monotonic_us();
    if (begin<start || begin-start>AP_PROBE_LIMIT_US-3000) return false;
    for (unsigned n=0;n<1000000;n++) {
        uint64_t now=timer_monotonic_us();
        if (now<begin || now-start>AP_PROBE_LIMIT_US) return false;
        if (now-begin>=3000) return true;
        __asm__ volatile("pause");
    }
    return false;
}

static bool peer_run(void) {
    /* ap_c3_* numbers slots from zero. Their validated APIC IDs are 1..3. */
    count=3;
    coord_mode=PEER_MODE;
    coord_config=0x408;
    owner_pending=true;
    for (unsigned id=1;id<4;id++) {
        struct slot *s=&slots[id-1];
        if (rounds[id]!=32 || get(&s->state)!=1 || get(&s->fault) ||
            get(&s->ack)!=32 || (PEER_MODE==1 && get(&s->c3_cap)!=1))
            return coord_fail(11);
    }
    for (unsigned seq=1;seq<=AP_PROBE_ROUNDS;seq++) {
        uint64_t start=timer_monotonic_us();
        if (!ap_c3_prepare(1,seq,start)) return false;
        uint64_t t=0,c=0,p=0;
#ifndef PRO121_CPU_FIXTURE
        t=read64(0x10); c=read64(0x3fc); p=read64(0x3f8);
#endif
        bool held=peer_hold(start);
#ifndef PRO121_CPU_FIXTURE
        p=read64(0x3f8)-p; c=read64(0x3fc)-c; t=read64(0x10)-t;
        held=held && read64(0xe2)==coord_config;
#endif
        /* Always release all monitored lines, even after clock failure. */
        if (!ap_c3_finish(seq,start,t,c,p,held)) return false;
    }
    return coord_rounds==AP_PROBE_ROUNDS && !coord_fault;
}

static void peer_report(void) {
    for (unsigned i=0;i<coord_rounds;i++) {
        const struct coord_row *r=&coord_rows[i];
        console_printf("pro121-c3-row: %u %u %u %u %u %u %u %u %u %u %u\n",
            (uint64_t)i+1,r->us,r->tsc,r->core,r->package,
            r->peer_tsc[0],r->peer_core[0],r->peer_tsc[1],r->peer_core[1],
            r->peer_tsc[2],r->peer_core[2]);
    }
    for (unsigned i=0;i<3;i++) {
        struct slot *s=&slots[i];
        console_printf("pro121-c3-peer: id=%u armed=%u done=%u waits=%u early=%u before=%u after=%u\n",
            get(&s->apic),get(&s->armed),get(&s->done),get(&s->deep_count),
            get(&s->early),get(&s->config_before),get(&s->config_after));
    }
    console_printf("pro121-c3: v=1 synthetic=%u bsp=active hint=16 hold_us=3000 rounds=%u fault=%u policy_writes=0\n",
                   (uint64_t)(PEER_MODE==2),(uint64_t)coord_rounds,(uint64_t)coord_fault);
}
#endif
