/* Host-only object observations. The simulated device contents are never
 * inputs to the verdict. Serial numbers here denote independently witnessed
 * acquisition at the object, not the time a CPU load returned. */
struct object_read {
    uint64_t epoch,acquired;
    unsigned selector,offset;
    uint16_t value;
    bool valid;
};
struct restore_evidence {
    uint64_t epoch,issued,barrier;
    unsigned attempted;
    bool original_valid,exclusive,fenced,drained,independent,stable;
    uint16_t saved[2];
    struct object_read reads[4];
};

/* Evidence about this object only. No success path into recovery_begin. */
static bool object_confirmed(const struct restore_evidence *e,uint64_t epoch,uint64_t last_issue) {
    if(!epoch || e->epoch!=epoch || !last_issue || e->issued!=last_issue ||
       e->barrier<=last_issue ||
       e->attempted!=3 || !e->original_valid || !e->exclusive || !e->fenced ||
       !e->drained || !e->independent || !e->stable)return false;
    uint64_t previous=e->barrier;
    for(unsigned i=0;i<4;i++) {
        const struct object_read *r=&e->reads[i];
        if(!r->valid || r->epoch!=epoch || r->acquired<=previous ||
           r->selector!=0x10000 || r->offset!=0x164+2*(i%2) ||
           r->value!=e->saved[i%2])return false;
        previous=r->acquired;
    }
    return true;
}

/* A stale lane returns the pre-test value. Its arrival can be arbitrarily
 * late. An ordinary read does not supply independent acquisition evidence. */
static struct restore_evidence observe_object(const uint16_t original[2],
        const uint16_t actual[2],unsigned attempted,unsigned stale) {
    struct restore_evidence e={.epoch=7,.issued=10,.barrier=11,.attempted=attempted,
        .original_valid=true,.exclusive=true,.fenced=true,.drained=true,
        .independent=true,.stable=true,.saved={original[0],original[1]}};
    for(unsigned i=0;i<4;i++) {
        unsigned lane=i%2;
        bool old=stale&(1u<<i);
        e.reads[i]=(struct object_read){7,old?1+i:12+i,0x10000,0x164+2*lane,
                                      old?original[lane]:actual[lane],true};
    }
    return e;
}
static bool repeated_match(const struct restore_evidence *e) {
    for(unsigned i=0;i<4;i++)if(e->reads[i].value!=e->saved[i%2])return false;
    return true;
}

#ifndef PRO112_PRIVATE
static void restore_tests(void) {
    const uint16_t pattern_b[]={0xaa55,0x55aa};
    const uint16_t seeds[][2]={{0x1234,0x5678},{0,0},{0xffff,0xffff},
                               {0xaa55,1},{2,0x55aa},{0xaa55,0x55aa}};
    unsigned total=0,dirty=0,hidden=0,confirmed=0;
    for(unsigned seed=0;seed<sizeof seeds/sizeof *seeds;seed++)
    /* Include the high-only mask as an out-of-order negative control.
     * The private client issues low first. */
    for(unsigned issued=0;issued<=3;issued++)
    for(unsigned lost=0;lost<=3;lost++) {
        if(lost&~issued)continue;
        uint16_t actual[2];
        for(unsigned j=0;j<2;j++)
            actual[j]=(issued&~lost)&(1u<<j)?seeds[seed][j]:pattern_b[j];
        bool changed=memcmp(actual,seeds[seed],sizeof actual)!=0;
        for(unsigned stale=0;stale<16;stale++) {
            struct restore_evidence e=observe_object(seeds[seed],actual,issued,stale);
            bool proven=object_confirmed(&e,7,10);
            assert(proven==(!changed && !stale && issued==3));
            total++;
            dirty+=changed;
            hidden+=changed && repeated_match(&e);
            confirmed+=proven;
            /* Even fresh-looking request IDs cannot certify a stale source. */
            e.independent=false;
            for(unsigned i=0;i<4;i++)e.reads[i].acquired=100+i;
            assert(!object_confirmed(&e,7,10));
        }
    }
    assert(total==864 && dirty==576 && hidden==108 && confirmed==11);
    printf("PASS restore: %u schedules, %u changed, %u false value matches, %u object-only confirmations\n",
           total,dirty,hidden,confirmed);
    struct restore_evidence good=observe_object(seeds[0],seeds[0],3,0);
    assert(object_confirmed(&good,7,10) && !object_confirmed(&good,8,10));
    assert(!object_confirmed(&good,7,11));
    /* Losing a restore can be observationally invisible when its lane
     * already equals the saved value. That cannot certify write delivery. */
    for(unsigned i=0;i<4;i++) {
        struct restore_evidence e=good;
        e.reads[i].acquired=i?e.reads[i-1].acquired:e.barrier;
        assert(!object_confirmed(&e,7,10));
        e=good;e.reads[i].epoch--;assert(!object_confirmed(&e,7,10));
        e=good;e.reads[i].selector++;assert(!object_confirmed(&e,7,10));
        e=good;e.reads[i].offset^=2;assert(!object_confirmed(&e,7,10));
        e=good;e.reads[i].valid=false;assert(!object_confirmed(&e,7,10));
        for(unsigned bit=0;bit<16;bit++) {
            e=good;e.reads[i].value^=1u<<bit;assert(!object_confirmed(&e,7,10));
        }
    }
    struct restore_evidence e=good;
    e.original_valid=false;assert(!object_confirmed(&e,7,10));
    e=good;e.exclusive=false;assert(!object_confirmed(&e,7,10));
    e=good;e.fenced=false;assert(!object_confirmed(&e,7,10));
    e=good;e.drained=false;assert(!object_confirmed(&e,7,10));
    e=good;e.stable=false;assert(!object_confirmed(&e,7,10));
    e=good;e.barrier=e.issued;assert(!object_confirmed(&e,7,10));

    /* The object verdict never clears prior clock/reset or pattern exposure.
     * A fresh device lifetime is separate from restoring previous contents. */
    struct d11_owner o={.state=QUALIFIED,.epoch=7,.serial=2};
    assert(recovery_begin(&o,true,true));
    recovery_fail(&o,D11_ABORT,true,true,3);
    assert(o.state==NEED_SAMPLES);
    requalify(&o);
    assert(recovery_begin(&o,true,true));
    o.exposed=true;
    recovery_fail(&o,D11_ABORT,true,true,16);
    assert(o.state==NEED_RESET && !recovery_begin(&o,true,true));
    assert(!recovery_sample(&o,baseline_sample(7,17)));
    assert(!full_reset_evidence(&o,7,true) && !full_reset_evidence(&o,8,false));
    for(unsigned cold=0;cold<2;cold++) {
        struct rp_trial r=rp_fixture(cold);
        r.owner=o;
        r.reset_confirmed=false;
        assert(rp_recover(&r)==(cold?RP_BLOCKED:RP_COLD_REQUIRED));
        assert(r.owner.state==NEED_RESET);
    }
    /* Recorded inherited errors fail the existing strict RP03 gate even
     * with synthetic reset proof. The flags alone cannot date the error. */
    for(unsigned cold=0;cold<2;cold++) {
        struct rp_trial r=rp_fixture(cold);
        r.owner=o;
        r.device_status=cold?0x10:0x11;
        r.ue=0x8000;
        r.ce=0x2000;
        assert(rp_recover(&r)==(cold?RP_BLOCKED:RP_COLD_REQUIRED));
        assert(r.owner.state==NEED_RESET && r.ue==0x8000 && r.ce==0x2000);
    }
    for(unsigned fault=0;fault<6;fault++) {
        struct rp_trial r=rp_fixture(true);
        r.owner=o;
        if(fault==1)r.power_off=false;
        if(fault==2)r.fresh_boot=false;
        if(fault==3)r.samples[1]=r.samples[0];
        if(fault==4)r.samples[0].drained=false;
        if(fault==5)r.samples[1].fenced=false;
        assert(rp_recover(&r)==(fault?RP_BLOCKED:RP_REQUALIFIED));
        assert(!r.pulses && !r.writes);
    }
    puts("PASS restore: object evidence cannot clear exposure, confirmed cold reset and fresh samples required on cold path");
}
#endif
