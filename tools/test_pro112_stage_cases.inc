/* One poll per group for deterministic cuts. Each execution starts with
 * fresh RAM and independent PCI/board admission. No interrupted retry. */
static unsigned modified,partial,verified,cases;
struct stage_receipt {
    unsigned callbacks,allocated,timers,reads,peak;
    uint16_t words[2];
};
static struct stage_receipt stage_case(enum stage_policy policy,unsigned cut,
                                       uint32_t input,unsigned fault,bool drop) {
    reset_fixture();
    synthetic_shadow(FULL_OK,false,0x0634,true);
    pi_model=ctl_model=tracing=inject_pmu=true;
    pi_word=0x3801;
    ctl_input[0]=0x12340000;
    echo_mode=policy!=BLOCK_ALL;
    pmu_input=input;
    clear_at=1;
    struct pattern_trial t={.original={0x1234,0x5678},.words={0x1234,0x5678},
                            .control=CONTROL,.fault=fault,.drop=drop};
    struct stage_run s={.policy=policy,.cut=cut};
    stage=&s;
    pattern=&t;
    assert(!run(0x200));
    cases++;
    verified+=verified_stores;
    stage=NULL;
    pattern=NULL;
    assert(!ops.master && !report.attached && !report.queried && !report.pending);
    assert(retirement.quarantined && retirement.restored && retirement.scrubbed);
    assert(!report.ring_count && !report.map_count && !report.packets);
    assert(ctl_matches==1 && echoes==(policy!=BLOCK_ALL));
    assert(report.writes==echoes+s.accepted && s.accepted==s.gpio+s.pmu+s.object);
    assert(s.completed==cursor+t.step && !poll_length);
    if(fault) {
        assert(!s.stopped && !report.timed_out && report.error==14);
        assert(t.step==(fault<=2?18:30) && !report.allocated && !report.timers);
    } else {
        assert(s.completed==cut && s.stopped && report.timed_out && !report.error);
    }
    if(s.completed>=PATTERN_START) {
        assert(poll_runs==20 && s.gpio==(policy>=GPIO_ONLY?2u:0u));
        assert(s.pmu==(policy>=THROUGH_PMU?9u:0u));
    }
    if(s.completed==STAGE_END) {
        assert(!memcmp(t.words,t.original,sizeof t.words));
        assert(s.object==(policy==THROUGH_PATTERN?19u:0u));
    }
    struct stage_receipt receipt={report.callbacks,report.allocated,report.timers,
                                 report.reads,report.peak,{t.words[0],t.words[1]}};
    memset(&t,0,sizeof t);
    assert(!run(0x200) && report.callbacks==receipt.callbacks);
    return receipt;
}
static void compare_stages(unsigned cut,uint32_t input,unsigned fault,bool drop) {
    struct stage_receipt a=stage_case(BLOCK_ALL,cut,input,fault,drop);
    for(unsigned policy=CHIP_ONLY;policy<=THROUGH_PATTERN;policy++) {
        struct stage_receipt b=stage_case(policy,cut,input,fault,drop);
        assert(a.callbacks==b.callbacks && a.allocated==b.allocated && a.timers==b.timers &&
               a.reads==b.reads && a.peak==b.peak && !memcmp(a.words,b.words,sizeof a.words));
    }
    unsigned step=cut>PATTERN_START?cut-PATTERN_START:0;
    if(fault)step=fault<=2?18:30;
    if(!fault && input==0x12340000) {
        modified+=a.words[0]!=0x1234 || a.words[1]!=0x5678;
        partial+=(a.words[0]!=0x1234)!=(a.words[1]!=0x5678);
    }
    /* Independent expected state at every interruption, including partial
     * writes to either half. Owner erasure is not a driver restore. */
    assert(a.words[0]==(step<9?0x1234:step<21?0x55aa:step<33?0xaa55:0x1234));
    assert(a.words[1]==(step<12?0x5678:step<24?0xaa55:step<36?0x55aa:0x5678));
}
static void stage_cases(void) {
    /* Capture the existing denied baseline once in this process. */
    reset_fixture();
    synthetic_shadow(FULL_OK,false,0x0634,true);
    pi_model=ctl_model=tracing=true;
    pi_word=0x3801;
    ctl_input[0]=0x12340000;
    pmu_input=UINT32_MAX;
    assert(!run(0x200) && report.error==14 && cursor==REQUESTS && poll_runs==20);
    for(unsigned cut=0;cut<=STAGE_END;cut++)compare_stages(cut,0x12340000,0,false);
    for(unsigned fault=1;fault<=4;fault++) {
        compare_stages(STAGE_END,0,fault,false);
        compare_stages(STAGE_END,0,fault,true);
    }
    for(unsigned i=0;i<32;i++) {
        uint32_t bit=UINT32_C(1)<<i;
        compare_stages(STAGE_END,bit,0,false);
        compare_stages(STAGE_END,~bit,0,false);
    }
    assert(modified==27 && partial==6 && cases==990);
    printf("PASS %u hosted cases, %u verified array stores, %u dirty cuts including %u single-half cuts\n",
           cases,verified,modified,partial);
    puts("PASS five RAM policies, 126 interruption points, 8 readback faults and 64 PMU inputs");
}
