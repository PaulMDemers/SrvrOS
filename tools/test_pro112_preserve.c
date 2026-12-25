/* Host-only D11 wrapper rehearsal. No PCI or MMIO backend, no STA.
 * The PCI fixture combines observations from different diagnostic releases.
 * Timing and all responses after the initial wrapper sample are synthetic. */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "test_pro112_d11_guard.h"
#include "test_pro112_d11_recovery.h"

#ifdef NDEBUG
#error Assertions are required for this host test
#endif

enum { RP_DEVICE, RP_COMMAND, RP_LINK, RP_EXT, BUS, COMMAND, DEVICE, LINK,
       BAR0, BAR_HIGH, WINDOW, UE, MASK, SEVERITY, CE, CE_MASK, CONTROL,
       DW0, DW1, DW2, DW3, OWNER, DRAIN, RESET_EVIDENCE, FIELDS };
struct image { uint32_t word[FIELDS]; };

static struct image fixture(bool ced) {
    return (struct image){.word={
        [RP_DEVICE]=ced?0x11000e:0x10000e, [RP_COMMAND]=0x100007,
        [RP_LINK]=0x70110043, [BUS]=0x20200, [COMMAND]=0x08100402,
        [DEVICE]=0x123c10, [LINK]=0x10110143, [BAR0]=0xa0600004,
        [WINDOW]=0x18001000, [UE]=0x8000, [SEVERITY]=0x62030,
        [CE]=0x2000, [CE_MASK]=0x2000, [CONTROL]=0xaf,
        [DW0]=0x40000001, [DW1]=3, [DW2]=0xa060043c,
        /* Hypothetical prerequisites. The archives do not grant these. */
        [OWNER]=1, [DRAIN]=1, [RESET_EVIDENCE]=1
    }};
}

struct request { unsigned offset, value; bool store; };
#define GET(x) {CLK_##x,0,false}
#define SET(x,v) {CLK_##x,v,true}
static const struct request script[]={
    GET(IOST), GET(CTL), GET(RESET), GET(STATUS),
    SET(CTL,7), GET(CTL), GET(STATUS), SET(RESET,1), GET(RESET),
    GET(STATUS), SET(RESET,0), GET(STATUS), GET(RESET), SET(CTL,5), GET(CTL)
};
enum { LENGTH=sizeof script/sizeof *script, OPS=2*LENGTH-2 };
/* A posted store only gets a local issue receipt. Keep model delivery
 * separate from the observer, which sees only the ordered script and reads. */
enum outcome { NORMAL, DROP, ECHO, LOST_READ, OLD_READ, LATE_READ };
struct observation {
    unsigned values[OPS], changed, unchanged;
    struct request pending;
    unsigned ctl, reset;
};
/* Hidden model history. The observer and the guard cannot consult this. */
struct reset_history {
    unsigned assertions, edges, releases;
    bool level_at_release;
};
enum assertion_plan { KEEP, OMIT, REPLACE_WITH_READ };
struct trial {
    struct image live;
    struct d11_owner owner;
    unsigned checks, issued, stores;
    struct observation seen;
    bool cross_check, require_transition;
    enum assertion_plan plan;
    struct reset_history history[2];
};
struct fault {
    unsigned checkpoint, field;
    uint32_t bits;
    unsigned late, bad;
    bool sticky, release_on_force;
    unsigned stale_asserted_reads;
    unsigned target;
    enum outcome outcome;
};

static bool stable(struct trial *t,const struct image *base,struct fault fault) {
    if(++t->checks==fault.checkpoint) {
        if(fault.sticky)t->live.word[fault.field]|=fault.bits;
        else t->live.word[fault.field]^=fault.bits;
    }
    return !memcmp(base->word,t->live.word,sizeof base->word);
}

static unsigned *slot(struct d11_sample *ram,unsigned offset) {
    switch(offset) {
    case CLK_CTL:return &ram->ctl;
    case CLK_RESET:return &ram->reset;
    case CLK_IOST:return &ram->iost;
    case CLK_STATUS:return &ram->status;
    default:return NULL;
    }
}

/* Only a fresh, successful same-register read can close an observation.
 * A status poll between RESET=0 and RESET readback cannot do so. */
static bool observe(struct observation *s,unsigned index,struct request r,unsigned value) {
    s->values[index]=value;
    if(r.store) {
        if(s->pending.store)return false;
        s->pending=r;
    } else if(r.offset==CLK_CTL || r.offset==CLK_RESET) {
        unsigned *previous=r.offset==CLK_CTL?&s->ctl:&s->reset;
        if(s->pending.store) {
            if(s->pending.offset!=r.offset || s->pending.value!=value)return false;
            if(*previous!=value)s->changed++;
            else s->unchanged++;
            s->pending=(struct request){0};
        }
        *previous=value;
    }
    return true;
}

static void deliver(struct d11_sample *ram,struct request posted,
                    struct reset_history *history,bool release_on_force) {
    if(posted.offset==CLK_CTL && posted.value==7 && release_on_force)ram->reset=0;
    if(posted.offset==CLK_RESET && ram->ctl==7) {
        if(posted.value==1) {
            history->assertions++;
            if(!ram->reset)history->edges++;
        } else {
            history->releases++;
            history->level_at_release=ram->reset==1;
        }
    }
    *slot(ram,posted.offset)=posted.value;
}

/* Counterfactual host-only branch. Require one or two fresh reads
 * before the idle poll. No store receipt is fabricated. The shared guard
 * still rejects omission. */
static bool alternate_read(struct d11_guard *g,unsigned value,enum assertion_plan plan) {
    if(g->second || g->error || g->stage!=D11_ASSERT || !g->pending || value!=1)
        return d11_stop(g,D11_VALUE);
    if(plan!=OMIT && plan!=REPLACE_WITH_READ)return d11_stop(g,D11_ORDER);
    g->stage=plan==OMIT?D11_PRE_CLEAR:D11_ASSERTED;
    return true;
}

static bool replay(struct trial *t,struct fault fault) {
    if(t->checks)return false; /* one attempt, including after a refusal */
    const struct image base=fixture(t->live.word[RP_DEVICE]==0x11000e);
    struct d11_sample ram=baseline_sample(1,2);
    if(!stable(t,&base,fault) ||
       !full_reset_evidence(&t->owner,1,t->live.word[RESET_EVIDENCE]) ||
       !recovery_sample(&t->owner,baseline_sample(1,1)) || !recovery_sample(&t->owner,ram) ||
       !recovery_begin(&t->owner,!(t->live.word[COMMAND]&4),t->live.word[DRAIN]))goto stop;
    t->seen.reset=ram.reset;
    struct request posted={0};
    uint64_t now=0;
    for(unsigned phase=0;phase<2;phase++) {
        struct d11_guard g={.stage=phase?D11_IOST:D11_START,.second=phase,.start=now,.now=now};
        for(unsigned i=phase?0:1;i<LENGTH;i++) {
            if(!phase && i==2)continue; /* reset still asserted at first entry */
            struct request r=script[i];
            bool alternate=t->plan!=KEEP && !phase && g.stage==D11_ASSERT;
            if(alternate && r.store && r.offset==CLK_RESET && r.value==1) {
                if(t->plan==OMIT)continue;
                r=(struct request)GET(RESET);
            }
            if(alternate && (r.store || r.offset!=CLK_RESET))goto stop;
            unsigned *cell=slot(&ram,r.offset);
            if(!cell || !stable(t,&base,fault))goto stop;
            uint64_t ticket=d11_issue(&g,now);
            if(!ticket)goto stop;
            t->issued++;
            enum outcome effect=t->stores==fault.target?fault.outcome:NORMAL;
            /* Model delivery by the next ordered read, even if that read
             * targets STATUS. Never use the issue ticket as delivery proof. */
            if(!r.store && posted.store) {
                if(effect!=DROP && effect!=ECHO)
                    deliver(&ram,posted,&t->history[phase],!phase && fault.release_on_force);
                posted=(struct request){0};
            }
            unsigned value=r.store?r.value:*cell;
            /* Valid local ticket, but the model returns the old reset
             * level on one or both pre-release observations. */
            if(!phase && !r.store && r.offset==CLK_RESET && fault.stale_asserted_reads &&
               (g.stage==D11_ASSERT || g.stage==D11_ASSERTED)) {
                fault.stale_asserted_reads--;
                value=1;
            }
            bool readback=!r.store && t->seen.pending.store && r.offset==t->seen.pending.offset;
            if(readback) {
                if(effect==ECHO)value=t->seen.pending.value;
                if(effect==LOST_READ)goto stop;
                if(effect==OLD_READ)ticket--;
                if(effect==LATE_READ)now+=D11_LIMIT_US+1;
            }
            if(t->issued==fault.bad)value^=0x80000000u;
            if(alternate) {
                if(!alternate_read(&g,value,t->plan))goto stop;
            } else if(!d11_check(&g,r.offset,4,r.store,value,false))goto stop;
            if(r.store) {
                unsigned known=r.offset==CLK_CTL?t->seen.ctl:t->seen.reset;
                if(t->require_transition && known==value)goto stop;
                t->owner.exposed=true;
                if(posted.store)goto stop;
                posted=r;
                t->stores++;
            }
            now+=t->issued==fault.late?D11_LIMIT_US+1:10;
            /* Guard tickets model software ordering, never PCIe tags. */
            if(!d11_complete(&g,ticket,now) || !stable(t,&base,fault) ||
               !observe(&t->seen,t->issued-1,r,value))goto stop;
            /* Ideal independent state observation in the host model only.
             * A second read through the same path need not be independent. */
            if(readback && t->cross_check && *cell!=value)goto stop;
        }
        if(g.stage!=D11_DONE || g.pending || posted.store || t->seen.pending.store)goto stop;
    }
    if(!stable(t,&base,fault))goto stop;
    return true; /* consistent transcript only, never a grant to continue */
stop:
    quarantine(&t->owner);
    return false;
}

static void refused(struct trial t,struct fault fault,unsigned issued) {
    assert(!replay(&t,fault) && t.issued==issued && t.owner.state==NEED_RESET);
    assert(!replay(&t,(struct fault){0}) && t.issued==issued);
}

#include "test_pro112_completion.inc"
#include "test_pro112_omit.inc"
#include "test_pro112_reset_timing.inc"
#include "test_pro112_propagation.inc"
#include "test_pro112_hold.inc"
#include "test_pro112_containment.inc"
#include "test_pro112_reassert.inc"
#include "test_pro112_resource_recovery.inc"

int main(void) {
    completion_tests();
    omission_tests();
    reset_timing_tests();
    hold_tests();
    last_reset_tests();
    containment_tests();
    resource_recovery_tests();
    propagation_tests();
    d11_guard_tests();
    recovery_tests();
    unsigned cases=0;
    for(unsigned ced=0;ced<2;ced++) {
        struct trial start={.live=fixture(ced)}, t=start;
        assert(replay(&t,(struct fault){0}) && t.issued==OPS && t.stores==8);
        assert(t.checks==2*OPS+2 && !memcmp(t.live.word,start.live.word,sizeof t.live.word));
        assert(!replay(&t,(struct fault){0}));
        for(unsigned c=1;c<=t.checks;c++) {
            unsigned issued=c==t.checks?OPS:(c-1)/2;
            for(unsigned f=0;f<FIELDS;f++)for(unsigned b=0;b<32;b++) {
                refused(start,(struct fault){.checkpoint=c,.field=f,.bits=UINT32_C(1)<<b},issued);
                cases++;
            }
        }
        for(unsigned i=1;i<=OPS;i++) {
            refused(start,(struct fault){.late=i},i);
            refused(start,(struct fault){.bad=i},i);
        }
        struct trial observed=start;
        observed.live.word[OWNER]=observed.live.word[DRAIN]=observed.live.word[RESET_EVIDENCE]=0;
        refused(observed,(struct fault){0},0);
    }
    printf("PASS both inherited baselines, %u bit faults, %u late/invalid operations\n",cases,4*OPS);
}
