/* Private STA query model. One fixed station, ChipControl input and
 * echo policy per process. No caller-supplied addresses or replies. */
static void echo_case(char **argv,const char *cut) {
    unsigned sprom,d4;
    read_ubuntu_pair(argv[2],&sprom,&d4);
    check_ubuntu_radio(argv[3]);
    assert(!strcmp(argv[5],"empty") || !strcmp(argv[5],"synthetic"));
    assert(!strcmp(argv[6],"zero") || !strcmp(argv[6],"pattern"));
    assert(!strcmp(argv[7],"store") || !strcmp(argv[7],"suppress"));
    bool empty=!strcmp(argv[5],"empty");
    query_ubuntu_chipcontrol=!strcmp(argv[6],"zero");
    suppress_echo=!strcmp(argv[7],"suppress");
    if(cut) {
        char extra;
        assert(sscanf(cut,"%u%c",&query_cut,&extra)==1 && query_cut && query_cut<=QUERY_OPS);
    }
    struct query_dma isolated={0};
    const struct phy_input input={PRO_PHY_VERSION,PRO_RADIO_REV};
    struct access_trial a={.sprom=sprom,.d4=d4,.current_d4=d4,.known=true,.scripted=true};
    compare_echo=true;
    query=&isolated;
    phy_test=&input;
    access_test=&a;
    descriptor_case(0,empty);
    access_test=NULL;
    phy_test=NULL;
    assert(!query_cut && query_complete(query) && !intercepting && !ops.master && !echo_guard);
    assert(ctl_reads==1 && ctl_matches==1 && cc_writes==1 && echoes==1 && suppressed==suppress_echo+(unsigned)__builtin_popcount(loss_mask));
    assert(!report.refusals && !report.mastered && !report.attempted && !report.published);
    assert(!report.map_count && !report.active && !report.up && !report.powered);
    assert(retirement.restored && retirement.scrubbed && retirement.quarantined && !attach_and_retire());
    assert(a.unchanged==1 && !a.denied_cfg && a.requests_d4==1);
    assert(bar_events==report.reads+report.writes+query->reads+query->writes+suppressed);
    assert(report.ring_count==report.ring_frees && report.ring_count==(empty?9u:10u));
    unsigned reads_skipped=have_ht?10:0, stores_skipped=have_ht?5:0;
    unsigned omitted=omitted_pll_ops();
    assert(omitted==reads_skipped+stores_skipped);
    assert(query_cc+stores_skipped==118 && query_d11==(empty?70u:71u) && query_clock==(empty?14u:19u));
    assert(query_cr4==(empty?0u:5u) && query_detach==(empty?0u:3u));
    if(!empty) {
        assert(bar_events+omitted==820 && report.reads+reads_skipped==548 && report.writes+suppressed+stores_skipped==213);
        assert(a.cfg_reads==34 && a.cfg_writes==131 && retirement.observed);
        compare_ubuntu_sta(argv[4]);
    } else {
        assert(bar_events+omitted==785 && report.reads+reads_skipped==524 && report.writes+suppressed+stores_skipped==202);
        assert(a.cfg_reads==28 && a.cfg_writes==127);
        assert(!retirement.observed && !report.attached && !report.queried && report.error==22);
    }
    printf("END %u %u %u %u %u %u %u %u %u %u\n",bar_events,pci_events,a.cfg_reads,
           report.reads,report.writes,suppressed,report.error,report.ring_count,
           query->reads,query->writes);
}
