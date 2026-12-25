/* Hypothetical evidence only. No hardware backend supplies these facts.
 * The owner cannot inspect the target banks or observe delivery. */
#include "test_pro112_resources.h"

enum pmu_requirement {
    PMU_EXCLUSIVE, PMU_FENCE, PMU_DMA_ISOLATED, PMU_IRQ_BLOCKED, PMU_DRAINED,
    PMU_ERROR_MONITOR, PMU_STALL_EXIT, PMU_RESET_PATH, PMU_REQUIREMENTS
};
enum { PMU_REQUIRED=(1u<<PMU_REQUIREMENTS)-1 };
static const struct { unsigned offset,value; } pmu_stores[]={
    {0x620,6},{0x628,0x200001},{0x660,6},{0x664,0x09048562},
    {0x660,14},{0x664,0x09048562},{0x3600,0x01770781}
};
enum { PMU_STORES=sizeof pmu_stores/sizeof *pmu_stores };
struct pmu_sequence {
    uint64_t epoch;
    unsigned issued;
};

/* Prior ChipCommon stores would already have exposed the device. Bind
 * this continuation to that sequence, even across an external reset. */
static bool pmu_issue(struct d11_owner *o,struct pmu_sequence *s,
                      unsigned step,unsigned evidence) {
    if(o->state!=IN_SEQUENCE || !o->epoch || o->epoch!=s->epoch || !o->exposed)
        return false;
    if(step!=s->issued || step>=PMU_STORES || evidence!=PMU_REQUIRED) {
        recovery_fail(o,D11_DENIED,evidence&(1u<<PMU_FENCE),
                      evidence&(1u<<PMU_DRAINED),o->serial+1);
        return false;
    }
    s->issued++;
    return true;
}

static void pmu_quarantine_test(struct d11_owner o,struct pmu_sequence s) {
    unsigned issued=s.issued;
    assert(o.state==NEED_RESET && o.exposed);
    assert(!pmu_issue(&o,&s,0,PMU_REQUIRED));
    assert(!pmu_issue(&o,&s,issued,PMU_REQUIRED));
    if(issued)assert(!pmu_issue(&o,&s,issued-1,PMU_REQUIRED));
    assert(!recovery_sample(&o,baseline_sample(7,3)));
    assert(!recovery_begin(&o,true,true));
    assert(!full_reset_evidence(&o,7,true) && !full_reset_evidence(&o,8,false));
    assert(full_reset_evidence(&o,8,true));
    requalify(&o);
    assert(!pmu_issue(&o,&s,issued,PMU_REQUIRED));
    assert(recovery_begin(&o,true,true));
    o.exposed=true; /* Even if another sequence later reaches this point. */
    assert(!pmu_issue(&o,&s,issued,PMU_REQUIRED) && s.issued==issued);
}

static bool same_effects(struct pmu_effects a,struct pmu_effects b) {
    return a.resource==b.resource && a.pll==b.pll && a.timers==b.timers &&
           a.coefficients==b.coefficients && a.updates==b.updates;
}

static void resource_recovery_tests(void) {
    unsigned denied=0,reordered=0,interrupted=0,indistinguishable=0;
    const unsigned pll[]={0,6,14};
    for(unsigned r=0;r<=6;r+=6)for(unsigned p=0;p<3;p++) {
        struct pmu_effects banks={.resource=r,.pll=pll[p]};
        struct d11_owner o={.state=IN_SEQUENCE,.epoch=7,.serial=2,.exposed=true};
        struct pmu_sequence s={.epoch=o.epoch};
        for(unsigned i=0;i<PMU_STORES;i++) {
            /* Remove each prerequisite in turn before this store. */
            for(unsigned bit=0;bit<PMU_REQUIREMENTS;bit++) {
                struct d11_owner lost=o;
                struct pmu_sequence prefix=s;
                assert(!pmu_issue(&lost,&prefix,i,PMU_REQUIRED^(1u<<bit)));
                assert(prefix.issued==i);
                pmu_quarantine_test(lost,prefix);
                denied++;
            }
            for(unsigned other=0;other<PMU_STORES;other++) {
                if(other==i)continue;
                struct d11_owner wrong=o;
                struct pmu_sequence prefix=s;
                assert(!pmu_issue(&wrong,&prefix,other,PMU_REQUIRED));
                assert(prefix.issued==i);
                pmu_quarantine_test(wrong,prefix);
                reordered++;
            }
            assert(pmu_issue(&o,&s,i,PMU_REQUIRED));
            struct pmu_effects delivered=banks;
            pmu_deliver(&delivered,pmu_stores[i].offset,pmu_stores[i].value);
            if(same_effects(delivered,banks))indistinguishable++;
            /* Interrupt before delivery, after delivery, or with the
             * store arriving after the owner has quarantined the device. */
            for(unsigned when=0;when<3;when++) {
                struct d11_owner stopped=o;
                struct pmu_effects target=when==1?delivered:banks;
                recovery_fail(&stopped,D11_ABORT,true,true,o.serial+1);
                if(when==2)pmu_deliver(&target,pmu_stores[i].offset,pmu_stores[i].value);
                pmu_quarantine_test(stopped,s);
                assert(same_effects(target,when?delivered:banks));
                interrupted++;
            }
            banks=delivered;
        }
        assert(banks.resource==6 && banks.timers==0x40 && banks.pll==14 &&
               banks.coefficients==0x4040 && banks.updates==1);
        assert(!pmu_issue(&o,&s,PMU_STORES,PMU_REQUIRED));
        pmu_quarantine_test(o,s);
    }
    assert(denied==336 && reordered==252 && interrupted==126 && indistinguishable==5);
    puts("PASS PMU recovery: 336 missing prerequisites, 252 out of order, 126 interruptions, 5 unchanged selectors");
}
