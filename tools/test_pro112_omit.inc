/* Evaluate hypotheses after the replay. None is a device specification.
 * Only the host fixture knows whether a write reached the wrapper. */
enum reset_rule { LEVEL_ONLY, ASSERT_WHILE_FORCED, RISING_EDGE };

static bool reset_satisfied(const struct reset_history *h,enum reset_rule rule) {
    if(h->releases!=1 || !h->level_at_release)return false;
    switch(rule) {
    case LEVEL_ONLY:return true;
    case ASSERT_WHILE_FORCED:return h->assertions==1;
    case RISING_EDGE:return h->edges==1;
    }
    return false;
}

static void compare_rules(struct trial *t,bool written,bool edge) {
    assert(reset_satisfied(&t->history[0],LEVEL_ONLY));
    assert(reset_satisfied(&t->history[0],ASSERT_WHILE_FORCED)==written);
    assert(reset_satisfied(&t->history[0],RISING_EDGE)==edge);
    /* Phase two starts released. No omission is allowed there. */
    for(enum reset_rule r=LEVEL_ONLY;r<=RISING_EDGE;r++)
        assert(reset_satisfied(&t->history[1],r));
}

static void omission_tests(void) {
    struct d11_guard original={.stage=D11_ASSERT};
    assert(!d11_check(&original,CLK_RESET,4,false,1,false) && original.error==D11_ORDER);
    struct d11_guard second={.stage=D11_ASSERT,.second=true,.pending=1};
    assert(!alternate_read(&second,1,OMIT));
    unsigned drift=0;
    for(unsigned ced=0;ced<2;ced++) {
        struct trial start={.live=fixture(ced)}, keep=start, lost=start;
        assert(replay(&keep,(struct fault){0}));
        assert(replay(&lost,(struct fault){.target=2,.outcome=DROP}));
        compare_rules(&keep,true,false);
        compare_rules(&lost,false,false);
        indistinguishable(&keep,&lost);

        for(enum assertion_plan plan=OMIT;plan<=REPLACE_WITH_READ;plan++) {
            struct trial alternate=start;
            alternate.plan=plan;
            alternate.require_transition=true;
            struct trial omit=alternate;
            assert(replay(&omit,(struct fault){0}));
            assert(omit.stores==7 && omit.seen.changed==7 && !omit.seen.unchanged);
            unsigned count=plan==OMIT?OPS-1:OPS;
            assert(omit.issued==count && keep.stores==8 && omit.checks==count*2+2);
            /* Align the values after removing the sixth operation if skipped. */
            for(unsigned i=0;i<count;i++)
                assert(omit.seen.values[i]==keep.seen.values[i+(plan==OMIT && i>=5)]);
            assert(!memcmp(keep.live.word,omit.live.word,sizeof keep.live.word));
            compare_rules(&omit,false,false);

            struct fault disturbed={.release_on_force=true};
            struct trial restored=start;
            assert(replay(&restored,disturbed));
            compare_rules(&restored,true,true);
            struct trial stopped=alternate;
            assert(!replay(&stopped,disturbed) && stopped.owner.state==NEED_RESET);
            assert(stopped.stores==1 && stopped.issued==6 && !stopped.history[0].releases);
            for(unsigned stale=1;stale<=2;stale++) {
                struct trial hidden=alternate;
                struct fault old={.release_on_force=true,.stale_asserted_reads=stale};
                if(plan==REPLACE_WITH_READ && stale==1) {
                    refused(hidden,old,7);
                } else {
                    assert(replay(&hidden,old));
                    assert(!memcmp(hidden.seen.values,omit.seen.values,sizeof omit.seen.values));
                    assert(!reset_satisfied(&hidden.history[0],LEVEL_ONLY));
                }
            }
            disturbed.target=2;
            disturbed.outcome=DROP;
            refused(start,disturbed,7);

            for(unsigned op=1;op<=count;op++) {
                refused(alternate,(struct fault){.bad=op},op);
                refused(alternate,(struct fault){.late=op},op);
            }
            for(unsigned store=1;store<=7;store++) {
                struct trial t=alternate;
                assert(!replay(&t,(struct fault){.target=store,.outcome=DROP}));
                assert(t.stores==store && t.owner.state==NEED_RESET);
            }
            for(unsigned c=1;c<=omit.checks;c++) {
                unsigned issued=c==omit.checks?count:(c-1)/2;
                for(unsigned f=0;f<FIELDS;f++)for(unsigned b=0;b<32;b++) {
                    refused(alternate,(struct fault){.checkpoint=c,.field=f,.bits=UINT32_C(1)<<b},issued);
                    drift++;
                }
            }
        }
    }
    assert(drift==175104);
    puts("PASS repeated stale levels can hide a clock disturbance despite fresh tickets");
    printf("PASS keep/omit/lost assertion: level, forced write and edge rules, "
           "clock disturbance, %u alternative profile faults\n",drift);
}
