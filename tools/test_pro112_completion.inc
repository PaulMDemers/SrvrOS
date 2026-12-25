/* Compare externally visible traces for the same fixed request script.
 * A true replay result means consistency, never proof of delivery. */
static void indistinguishable(const struct trial *reference,const struct trial *other) {
    assert(reference->issued==OPS && other->issued==OPS);
    assert(reference->checks==other->checks && reference->stores==other->stores);
    assert(!memcmp(reference->seen.values,other->seen.values,sizeof reference->seen.values));
    assert(!memcmp(reference->live.word,other->live.word,sizeof reference->live.word));
    assert(other->seen.changed==7 && other->seen.unchanged==1);
}

static void completion_tests(void) {
    unsigned invisible=0, visible=0, missed=0, echoed=0, rejected=0;
    for(unsigned ced=0;ced<2;ced++) {
        struct trial start={.live=fixture(ced)}, clean=start;
        assert(replay(&clean,(struct fault){0}));
        indistinguishable(&clean,&clean);
        struct trial strict=start;
        strict.require_transition=true;
        assert(!replay(&strict,(struct fault){0}) && strict.stores==1 &&
               strict.seen.changed==1 && strict.owner.state==NEED_RESET);
        /* The first RESET=1 repeats the initial asserted state. */
        for(unsigned store=1;store<=8;store++) {
            for(enum outcome kind=DROP;kind<=LATE_READ;kind++) {
                struct trial t=start;
                struct fault fault={.target=store,.outcome=kind};
                bool matched=replay(&t,fault);
                struct trial extra=start;
                extra.cross_check=true;
                bool consistent=replay(&extra,fault);
                assert(consistent==(store==2 && (kind==DROP || kind==ECHO)));
                if(consistent)indistinguishable(&clean,&extra);
                else assert(extra.stores==store && extra.owner.state==NEED_RESET);
                /* For a synthetic false echo the next phase independently
                 * rereads RESET and CTL, catching drops of stores 3 and 4.
                 * Other effects can be overwritten or never read again. */
                bool blind=(kind==DROP && store==2) ||
                           (kind==ECHO && store!=3 && store!=4);
                assert(matched==blind);
                if(matched) {
                    indistinguishable(&clean,&t);
                    if(kind==DROP)missed++;
                    else echoed++;
                } else {
                    unsigned last=kind==ECHO?4:store;
                    assert(t.owner.state==NEED_RESET && t.stores==last);
                    assert(!replay(&t,(struct fault){0}));
                    rejected++;
                }
            }
        }
        /* The endpoint already records Completer Abort, Advisory Non-Fatal,
         * Non-Fatal Error Detected and PCI Signaled Target Abort. RP03 CED
         * is inherited only on the reboot profile. Inject each independently. */
        static const struct { unsigned field; uint32_t mask; } flags[]={
            {UE,0x8000},{CE,0x2000},{DEVICE,0x20000},{COMMAND,0x08000000},
            {RP_DEVICE,0x10000}
        };
        for(unsigned i=0;i<sizeof flags/sizeof *flags;i++) {
            for(unsigned c=1;c<=clean.checks;c++) {
                struct trial t=start;
                struct fault f={.checkpoint=c,.field=flags[i].field,
                                .bits=flags[i].mask,.sticky=true};
                if(replay(&t,f)) {
                    assert(start.live.word[f.field]&f.bits);
                    indistinguishable(&clean,&t);
                    invisible++;
                } else {
                    assert(!ced && f.field==RP_DEVICE && t.checks==c);
                    assert(t.owner.state==NEED_RESET);
                    visible++;
                }
            }
        }
    }
    assert(invisible==522 && visible==58 && missed==2 && echoed==12 && rejected==66);
    puts("PASS ideal state cross-check still misses lost RESET=1. Transition policy stops before it.");
    printf("PASS identical observations for %u sticky repeats, %u dropped assertions, "
           "%u synthetic echoes. Stopped %u new flags and %u transaction faults.\n",
           invisible,missed,echoed,visible,rejected);
}
