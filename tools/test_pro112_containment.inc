/* Host policy for a qualified hypothetical owner. The original permissive
 * trace is used only as a counterexample in hold_tests. No device backend. */
static bool contained_attempt(struct d11_owner *owner,bool second,struct hold_fault fault,
                              struct hold_result *out) {
    if(owner->state!=IN_SEQUENCE || !owner->epoch)return false;
    bool ok=hold_replay(second,fault,out,REQUIRE_INDEPENDENT);
    owner->exposed|=out->stores!=0;
    /* Even an unexpected fall-through cannot grant further work. */
    assert(!ok && !out->run_stores && out->clear_stores<=1 && out->stores<=3);
    recovery_fail(owner,out->error,true,true,owner->serial+1);
    return true;
}

static struct hold_result contained_case(bool second,struct hold_fault fault) {
    /* Phase two is an isolated entry fixture, never a continuation after
     * phase one's uncertain release. */
    struct d11_owner o={.state=IN_SEQUENCE,.epoch=7,.serial=2,.exposed=second};
    struct hold_result result={0};
    assert(contained_attempt(&o,second,fault,&result));
    assert(result.error && o.state==NEED_RESET && o.exposed);
    /* Discard the request context. A clean-looking late sample, another
     * attempt, an unverified power cycle or the old epoch cannot reopen it. */
    struct hold_result next={0};
    assert(!contained_attempt(&o,!second,(struct hold_fault){0},&next) && !next.stores);
    assert(!recovery_sample(&o,baseline_sample(7,3)));
    assert(!recovery_begin(&o,true,true));
    assert(!full_reset_evidence(&o,7,true) && !full_reset_evidence(&o,8,false));
    assert(o.state==NEED_RESET && o.exposed);
    assert(!contained_attempt(&o,second,(struct hold_fault){0},&next) && !next.stores);
    /* Synthetic external evidence only. Nothing here resets the device. */
    assert(full_reset_evidence(&o,8,true) && !o.exposed);
    assert(!recovery_sample(&o,baseline_sample(7,4)));
    requalify(&o);
    assert(o.state==QUALIFIED);
    return result;
}

static bool core_up(unsigned control,unsigned reset) {
    /* Predicate shared by the archived BCM4360, BCMA and brcmfmac sources. */
    return (control&3)==1 && !(reset&1);
}

static void compare_release(const struct hold_result *released,const struct hold_result *stuck) {
    assert(released->unconfirmed && stuck->unconfirmed);
    assert(!released->reset_at_decision && stuck->reset_at_decision);
    assert(released->reads==stuck->reads && released->polls==stuck->polls);
    assert(!memcmp(released->levels,stuck->levels,released->reads));
    assert(released->first_high==stuck->first_high && released->clear_issue==stuck->clear_issue);
    assert(released->decision==stuck->decision && released->stores==3 && stuck->stores==3);
    assert(released->clear_stores==1 && stuck->clear_stores==1);
    unsigned low=stuck->levels[stuck->reads-1];
    assert(!core_up(7,low) && core_up(5,low) && !core_up(5,stuck->reset_at_decision));
}

static void containment_tests(void) {
    unsigned pairs=0;
    /* The passive archives supply neither full reset evidence nor drain.
     * They cannot even start the synthetic post-exposure experiment. */
    struct d11_owner unqualified={0};
    struct hold_result untouched={0};
    assert(!contained_attempt(&unqualified,false,(struct hold_fault){0},&untouched));
    assert(!untouched.stores && !untouched.reads);
    for(unsigned i=0;i<2;i++) {
        struct d11_owner recovery={0};
        assert(full_reset_evidence(&recovery,1,true));
        assert(recovery_sample(&recovery,baseline_sample(1,1)));
        struct d11_sample s=baseline_sample(1,2);
        s.drained=i;
        s.fenced=!i;
        assert(!recovery_sample(&recovery,s) && recovery.state==NEED_RESET);
        assert(!contained_attempt(&recovery,false,(struct hold_fault){0},&untouched));
        assert(!untouched.stores && !untouched.reads);
    }
    for(unsigned phase=0;phase<2;phase++) {
        for(unsigned lag=0;lag<=D11_LIMIT_US;lag++) {
            struct hold_fault f={.assertion_lag=lag};
            struct hold_result clean=contained_case(phase,f);
            f.drop_clear=true;
            f.stale_low=2;
            struct hold_result stuck=contained_case(phase,f);
            if(lag<=D11_LIMIT_US-HOLD_US-POLL_US-RUN_WAIT) {
                compare_release(&clean,&stuck);
                pairs++;
            } else {
                assert(clean.error==D11_EXPIRED && stuck.error==D11_EXPIRED);
                assert(!clean.clear_stores && !stuck.clear_stores);
            }
        }
        for(unsigned lag=0;lag<=RELEASE_LIMIT+1;lag++) {
            struct hold_result t=contained_case(phase,(struct hold_fault){.release_lag=lag});
            assert(t.clear_stores==1 && t.error==(lag<=RELEASE_LIMIT?D11_DENIED:D11_STUCK));
        }
        assert(contained_case(phase,(struct hold_fault){.drop_clear=true}).error==D11_STUCK);
        assert(contained_case(phase,(struct hold_fault){.drop_clear=true,.stale_low=1}).error==D11_VALUE);
        assert(contained_case(phase,(struct hold_fault){.drop_assert=true}).clear_stores==!phase);
        for(unsigned i=1;i<=4;i++) {
            assert(contained_case(phase,(struct hold_fault){.old_ticket=i}).error==D11_ORDER);
            assert(contained_case(phase,(struct hold_fault){.corrupt=i}).error==D11_VALUE);
        }
    }
    assert(pairs==11960);
    printf("PASS %u indistinguishable release pairs, quarantine before run, no retry\n",pairs);
}
