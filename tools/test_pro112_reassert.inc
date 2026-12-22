/* Sweep the observer and the actual decision separately. None of the
 * hidden state is available to the containment gate. */
/* Separate assertion experiment. Phase two starts low. Vary the delay
 * from wrapper acceptance to core assertion, holding release latency at
 * zero. End at release issue so no ordering of overlapping commands is
 * assumed. Independent feedback is sampled only at the normal read times. */
static void assertion_propagation_tests(void) {
    unsigned short_hold=0, overlap=0;
    for(unsigned delivery=0;delivery<=2*ASSERT_WAIT;delivery++) {
        struct hold_fault f={.assertion_lag=delivery};
        struct hold_result observed=contained_case(true,f);
        assert(observed.unconfirmed && observed.levels[0] && observed.levels[1]);
        uint64_t budget=observed.clear_issue-delivery;
        for(unsigned propagation=0;propagation<=2*HOLD_US+1;propagation++) {
            uint64_t core_high=delivery+propagation;
            bool first_high=core_high<=observed.first_high;
            if(!first_high) {
                /* Timely direct feedback would reject this first low. */
                struct hold_fault low=f;
                low.invert=1;
                struct hold_result stopped=contained_case(true,low);
                assert(stopped.error==D11_VALUE && !stopped.clear_stores);
            }
            if(propagation>=budget) {
                overlap++;
                assert(!first_high);
            } else if(observed.clear_issue-core_high<HOLD_US) {
                short_hold++;
                assert(!first_high);
            } else assert(first_high);
        }
    }
    assert(short_hold==189 && overlap==197);
    printf("PASS 462 assertion schedules: %u short holds, %u overlapping commands\n",
           short_hold,overlap);
}

static void propagation_tests(void) {
    assertion_propagation_tests();
    unsigned delays=0, rebounds=0, caught=0, hidden=0, unsafe=0;
    for(unsigned phase=0;phase<2;phase++) {
        struct hold_result normal=contained_case(phase,(struct hold_fault){0});
        for(unsigned lag=0;lag<=RELEASE_LIMIT+1;lag++) {
            struct hold_fault f={.path={.release_us=lag}};
            struct hold_result core=contained_case(phase,f);
            f.path.release_us=0;
            f.path.feedback_us=lag;
            struct hold_result feedback=contained_case(phase,f);
            /* Delay inside the core and delay on the return path cannot
             * be distinguished from these monotone reads alone. */
            assert(core.error==feedback.error && core.decision==feedback.decision);
            assert(core.reads==feedback.reads && !memcmp(core.levels,feedback.levels,core.reads));
            if(lag<=RELEASE_LIMIT) {
                assert(core.unconfirmed && !core.reset_at_decision && !feedback.reset_at_decision);
                assert(core.decision-core.clear_issue==((lag+POLL_US-1)/POLL_US+1)*POLL_US);
            } else assert(core.error==D11_STUCK);
            f.path=(struct propagation){.reports=COMMAND_LATCH,.release_us=lag};
            struct hold_result latch=contained_case(phase,f);
            assert(latch.unconfirmed && latch.decision==normal.decision);
            assert(latch.reset_at_decision==(lag>POLL_US));
            if(lag>POLL_US)compare_release(&normal,&latch);
            delays+=3;
        }
        struct hold_fault stuck={.path={.stuck=true}};
        assert(contained_case(phase,stuck).error==D11_STUCK);
        stuck.path.reports=COMMAND_LATCH;
        struct hold_result misleading=contained_case(phase,stuck);
        compare_release(&normal,&misleading);

        /* First decision at 10 us plus any gap. Feedback may be one
         * poll behind. Vary pulse onset and width at 1 us resolution.
         * Start 31 also exercises a transition beyond every decision. */
        for(unsigned lag=0;lag<=POLL_US;lag+=POLL_US)
        for(unsigned gap=0;gap<=POLL_US;gap++)
        for(unsigned start=1;start<=3*POLL_US+1;start++)
        for(unsigned width=0;width<=POLL_US+1;width++) {
            struct hold_fault f={.path={.feedback_us=lag,.decision_gap_us=gap,
                                       .reassert_us=start,.width_us=width}};
            struct hold_result r=contained_case(phase,f);
            rebounds++;
            /* At either lag the second low sample would reflect core
             * time 10. A visible high here must stop the poll. */
            if(start<=POLL_US && (!width || start+width>POLL_US)) {
                assert(!r.unconfirmed && r.error==D11_VALUE && r.clear_stores==1);
                caught++;
                continue;
            }
            unsigned at=POLL_US+lag+gap;
            bool high=start<=at && (!width || start+width>at);
            assert(r.unconfirmed && r.decision-r.clear_issue==at && r.reset_at_decision==high);
            if(start<=at)hidden++;
            if(high) {
                unsafe++;
                struct hold_result trace=hold_case(phase,f,true,4);
                assert(trace.running_in_reset);
            }
        }

        /* Perfect instantaneous feedback can still miss a later high.
         * At 11 us, the last low at 10 us is already out of date. */
        struct hold_fault race={.path={.reassert_us=POLL_US+1,.decision_gap_us=1}};
        struct hold_result changed=contained_case(phase,race);
        race.path.reassert_us=0;
        struct hold_result steady=contained_case(phase,race);
        compare_release(&steady,&changed);

        /* Delays add, they do not get separate deadline budgets. */
        struct hold_fault edge={.release_lag=1000,.path={.release_us=3000,.feedback_us=1000}};
        assert(contained_case(phase,edge).unconfirmed);
        edge.path.feedback_us++;
        assert(contained_case(phase,edge).error==D11_STUCK);
        edge.path.feedback_us--;
        edge.path.decision_gap_us=D11_LIMIT_US;
        assert(contained_case(phase,edge).error==D11_EXPIRED);
    }
    assert(delays==30012 && rebounds==16368);
    printf("PASS %u propagation cases and %u rebound cases: %u detected, "
           "%u hidden by decision (%u still high), %u later\n",
           delays,rebounds,caught,hidden,unsafe,rebounds-caught-hidden);
}
