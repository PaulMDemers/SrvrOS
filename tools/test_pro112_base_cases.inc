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
static void probe_baseline(void) {
    reset_fixture();
    synthetic_shadow(FULL_OK,false,0x0634,true);
    pi_model=ctl_model=tracing=true;
    pi_word=0x3801;
    ctl_input[0]=0x12340000;
    pmu_input=UINT32_MAX;
    assert(!run(0x200) && report.error==14 && cursor==REQUESTS && poll_runs==20);
}
static void base_cases(void) {
    probe_baseline();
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

static void descriptor_case(unsigned fail,bool empty_mac) {
    struct descriptor_trial trial={.fail=fail,.empty_mac=empty_mac};
    struct base_probe t={.cut=UINT32_MAX};
    probe_plan(&t,16,16,0,0xff0);
    desc=&trial;
    probe_script=&t;
    descriptor_plan();
    wrapper_case(0x1008,0x1008,3,sizeof pool);
    desc=NULL;
    probe_script=NULL;
    assert(shadow_reads==WORDS);
    assert(t.index==t.count && t.writes==5 && !t.denied);
    assert(trial.requests==(fail?fail:empty_mac?9:10));
    assert(trial.issued==trial.requests-(fail!=0));
    for(unsigned i=0;i<trial.issued;i++)assert(!trial.live[i].length);
    assert(report.ring_count==trial.issued && report.ring_frees==trial.issued);
    assert(!report.allocated && !report.timers && !run(0x200));
    if(fail || empty_mac) {
        assert(!report.attached && !report.queried && !report.detach_started);
        assert(report.error==(empty_mac?22:fail==10?103:19));
        if(empty_mac && !access_test)
            printf("PASS empty MAC after %u R11 words, error %u, %u allocations, all freed, no query\n",
                   shadow_reads,report.error,trial.issued);
    } else {
        assert(trial.peak_live==6 && trial.count==124);
        assert(report.attached && report.queried && !report.error);
        assert(report.detach_started && report.detach_returned && report.reclaimed==1);
        if(!board_test)assert(retirement.source==PRO112_PCI_ID && report.rev.boardrev==0x2420);
        assert(report.rev.phy==11 && !report.rev.analog);
        if(!phy_test)assert(report.rev.phyrev==1 && report.rev.radio==0x42069000);
        if(!access_test)printf("PASS synthetic GET_REVINFO board=%x rev=%x core=%u, %u allocations, peak live %u, all freed, detached, still refused\n",
               report.rev.board,report.rev.boardrev,report.rev.core,trial.issued,trial.peak_live);
    }
}
static void descriptor_cases(void) {
    probe_baseline();
    descriptor_case(0,true);
    for(unsigned i=1;i<=10;i++)descriptor_case(i,false);
    descriptor_case(0,false);
    puts("PASS missing MAC and ten allocation failures, no DMA mappings or publication");
}

enum d4_expectation { ORIGINAL_DENIALS, EQUAL_VALUE, CHANGED_VALUE, UNKNOWN_VALUE, DRIFTED_VALUE };
static void access_pair(unsigned sprom,unsigned d4,enum d4_expectation expected,bool trace) {
    bool known=expected!=UNKNOWN_VALUE,compare=expected==ORIGINAL_DENIALS,equal=expected==EQUAL_VALUE;
    struct access_trial a={
        .sprom=sprom,.d4=d4,.current_d4=expected==DRIFTED_VALUE?d4^1u:d4,
        .known=known,.trace=trace,.scripted=!compare
    };
    access_test=&a;
    descriptor_case(0,false);
    access_test=NULL;
    assert(a.cfg_reads==34 && a.cfg_writes==131);
    assert(a.reads88==1 && a.reads_d4==3 && a.requests_d4==1);
    assert(a.unchanged==equal && a.denied_cfg==!equal);
    if(!compare) {
        assert(report.reads+(query?query->reads:0)==590);
        assert(report.writes+(query?query->writes:0)==230);
    }
    assert(report.refusals==denied_reads+denied_writes+a.denied_cfg);
    if(compare) {
        assert(denied_reads==10074 && denied_writes==184 && report.refusals==10259);
    } else if(!equal) {
        assert(report.refusals==1 && report.refused==BAD_CFG && report.detail==0xd4);
    } else {
        assert(!report.refusals && !report.refused && !report.detail);
        assert(report.transaction_clean && retirement.observed && retirement.quarantined);
        assert(!model_revision(&report.rev));
        if(!board_test && !phy_test)fprintf(stderr,"PASS clean hosted attach, GET_REVINFO and detach: d4=%x, %u reads, %u writes, identity unapproved\n",
                d4,report.reads,report.writes);
    }
}
static void access_case(unsigned d4,enum d4_expectation expected) {
    access_pair(0,d4,expected,expected==ORIGINAL_DENIALS || (expected==EQUAL_VALUE && !d4));
}

/* Two operator-supplied Ubuntu passes. Keep the exact endpoint, subsystem
 * and measured pair pinned. Never feed an arbitrary transcript to STA. */
static void read_ubuntu_pair(const char *path,unsigned *sprom,unsigned *d4) {
    FILE *f=fopen(path,"rb");
    assert(f);
    unsigned pass[2][7];
    for(unsigned i=0;i<2;i++) {
        for(unsigned j=0;j<7;j++) {
            char line[10];
            assert(fgets(line,sizeof line,f) && strlen(line)==9 && line[8]=='\n');
            assert(strspn(line,"0123456789abcdef")==8 && sscanf(line,"%8x",&pass[i][j])==1);
        }
        const unsigned *r=pass[i];
        assert(r[0]==baseline[0] && r[1]==baseline[0x2c/4] && r[6]==r[0]);
        assert(r[2]==r[5] && r[3]==r[4]);
    }
    assert(fgetc(f)==EOF && !ferror(f));
    fclose(f);
    assert(!memcmp(pass[0],pass[1],sizeof pass[0]));
    *sprom=pass[0][2];
    *d4=pass[0][3];
    assert(*sprom==0 && *d4==0x400);
}
static void ubuntu_pair(const char *path) {
    unsigned sprom,d4;
    read_ubuntu_pair(path,&sprom,&d4);
    access_pair(0,0,EQUAL_VALUE,true);
    access_pair(sprom,d4,EQUAL_VALUE,true);
    /* Keep LTR set in both controls. A real change or drift still fails. */
    access_pair(sprom,d4|0x6000,CHANGED_VALUE,false);
    access_pair(sprom,d4,DRIFTED_VALUE,false);
    fprintf(stderr,"PASS Ubuntu +88=%08x +d4=%08x unchanged, OBFF change and drift refused\n",sprom,d4);
    puts("complete");
}
static void access_cases(void) {
    probe_baseline();
    access_case(0,ORIGINAL_DENIALS);
    access_case(0x2000,CHANGED_VALUE);
    access_case(0x4000,CHANGED_VALUE);
    access_case(0x6000,CHANGED_VALUE);
    access_case(UINT32_MAX,UNKNOWN_VALUE);
    access_case(0,UNKNOWN_VALUE);
    access_case(0,DRIFTED_VALUE);
    access_case(0,EQUAL_VALUE);
    access_case(1,EQUAL_VALUE);
    for(unsigned i=0;i<=10;i++) {
        struct access_trial a={.scripted=true,.known=true};
        access_test=&a;
        descriptor_case(i,i==0);
        access_test=NULL;
        assert(a.unchanged && !report.refusals && !retirement.observed);
    }
    fprintf(stderr,"PASS 10259 original refusals, six PCI negatives, missing MAC and ten allocation failures\n");
    puts("complete");
}

/* The amd64 object packs the radio ID at bit 12 and only the low
 * revision nibble at bit 28. Its GET_REVINFO anarev field is always
 * zero on this path, even if the PHY version has a nonzero high nibble. */
static void phy_case(unsigned sprom,unsigned d4,uint16_t version,uint16_t rev,bool trace) {
    const struct phy_input input={version,rev};
    assert(!phy_test && !board_test);
    phy_test=&input;
    access_pair(sprom,d4,EQUAL_VALUE,trace);
    phy_test=NULL;
    assert(report.rev.core==42 && report.rev.phy==((version>>8)&15));
    assert(report.rev.phyrev==(version&255) && report.rev.analog==0);
    assert(report.rev.radio==(((uint32_t)(rev&15)<<28)|0x02069000u));
}

/* Require the complete captured line before running the pinned inputs.
 * The packed GET_REVINFO field alone cannot distinguish 4 from 0x14. */
static void check_ubuntu_radio(const char *path) {
    char expected[192],line[sizeof expected];
    int n=snprintf(expected,sizeof expected,
        "pro112radio v1 ok pci=0000:02:00.0 sub=106b:0134 chip=4360r3 d11=42 "
        "phy=%04x writes=2 word0=%04x word1=%04x "
        "ioctl=00000045 iost=0000100c clk=030b0342 mac=00000400\n",
        (unsigned)PRO_PHY_VERSION,(unsigned)PRO_RADIO_REV,(unsigned)PRO_RADIO_ID);
    assert(n>0 && (size_t)n<sizeof expected);
    FILE *f=fopen(path,"rb");
    assert(f && fread(line,1,sizeof line,f)==(size_t)n && feof(f) && !ferror(f));
    assert(!memcmp(line,expected,(size_t)n));
    fclose(f);
    assert((((uint32_t)(PRO_RADIO_REV&15)<<28)|((uint32_t)PRO_RADIO_ID<<12))==0x42069000);
    if(!query_cut)fprintf(stderr,"PASS Ubuntu PHY %04x, raw revision %04x and radio ID %04x match hosted inputs\n",
            (unsigned)PRO_PHY_VERSION,(unsigned)PRO_RADIO_REV,(unsigned)PRO_RADIO_ID);
}

static void phy_cases(const char *path) {
    unsigned sprom,d4;
    read_ubuntu_pair(path,&sprom,&d4);
    assert(PRO_PHY_VERSION==((12u<<12)|(11u<<8)|1u));
    /* Emit just the paired traces. All other controls stay in RAM. */
    phy_case(sprom,d4,0x0b01,4,true);
    phy_case(sprom,d4,PRO_PHY_VERSION,PRO_RADIO_REV,true);
    assert(report.rev.phy==11 && report.rev.phyrev==1 && report.rev.radio==0x42069000);
    for(unsigned i=0;i<16;i++) {
        if(i!=0 && i!=12)phy_case(sprom,d4,(i<<12)|0xb01,4,false);
        if(i!=4)phy_case(sprom,d4,PRO_PHY_VERSION,i,false);
        if(i>=4)phy_case(sprom,d4,PRO_PHY_VERSION,4^(1u<<i),false);
    }
    for(unsigned i=0;i<=4;i++)if(i!=1)phy_case(sprom,d4,0xcb00|i,4,false);
    fprintf(stderr,"PASS hosted PHY: 16 analog inputs, revisions 0..4, anarev zero, radio 2069 with 16 revision nibbles and 12 upper-bit controls\n");
    puts("complete");
}
