static unsigned probe_cases,probe_cuts,probe_denials;
static void base_case(unsigned rx,unsigned tx,unsigned pointer,unsigned align,
                      unsigned capacity,unsigned cut) {
    struct base_probe t={.cut=cut};
    probe_plan(&t,rx,tx,pointer,align);
    probe_script=&t;
    wrapper_case(0x1008,0x1008,3,capacity);
    probe_script=NULL;
    assert(t.index==t.writes+t.reads);
    assert(!report.detach_started && !report.queried && !report.transaction_clean);
    assert(!report.mastered && !report.published && !ops.master);
    assert(!retirement.observed && retirement.restored && retirement.scrubbed && retirement.quarantined);
    assert(!run(0x200));
    if(cut<t.count) {
        assert(t.index==cut && report.timed_out && !t.vectors && !t.denied);
        probe_cuts++;
    } else {
        unsigned fit=(capacity-CLIENT_PEAK)/VECTOR_SPACE;
        assert(fit<=2 && t.acquired==fit && t.vectors==(fit?2u:1u));
        assert(t.denied==(fit==2) && t.writes==5 && t.index==t.count);
        assert(!report.pending && report.error==19 && !report.timed_out);
        probe_denials+=t.denied;
    }
    probe_cases++;
}
static void base_cases(void) {
    reset_fixture();
    synthetic_shadow(FULL_OK,false,0x0634,true);
    pi_model=ctl_model=tracing=true;
    pi_word=0x3801;
    ctl_input[0]=0x12340000;
    pmu_input=UINT32_MAX;
    assert(!run(0x200) && report.error==14 && cursor==REQUESTS && poll_runs==20);
    const unsigned full=CLIENT_PEAK+2*VECTOR_SPACE;
    for(unsigned i=0;i<32;i++) {
        unsigned bit=1u<<i;
        base_case(bit,~bit,bit,0,full,UINT32_MAX);
        base_case(~bit,bit,~bit,0xff0,full,UINT32_MAX);
    }
    for(unsigned i=0;i<4;i++) {
        unsigned rx=i&1?0xfffffff0:0xfffff000,tx=i&2?0xff0:0;
        for(unsigned cut=0;cut<18+(i&1)+(i>>1);cut++)
            base_case(rx,tx,0x1230,0,full,cut);
        const unsigned sizes[]={CLIENT_PEAK,CLIENT_PEAK+VECTOR_SPACE-1,
                                CLIENT_PEAK+VECTOR_SPACE,full-1,full};
        for(unsigned j=0;j<5;j++)base_case(rx,tx,0x1230,0xff0,sizes[j],UINT32_MAX);
    }
    assert(probe_cases==160 && probe_cuts==76 && probe_denials==68);
    printf("PASS RX/TX mask probes: %u cases, %u interrupted, %u DMA allocation requests refused, no mappings\n",
           probe_cases,probe_cuts,probe_denials);
}
