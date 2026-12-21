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
struct trial {
    struct image live;
    struct d11_owner owner;
    unsigned checks, issued, stores;
};
struct fault { unsigned checkpoint, field; uint32_t bits; unsigned late, bad; };

static bool stable(struct trial *t,const struct image *base,struct fault fault) {
    if(++t->checks==fault.checkpoint)t->live.word[fault.field]^=fault.bits;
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

static bool replay(struct trial *t,struct fault fault) {
    if(t->checks)return false; /* one attempt, including after a refusal */
    const struct image base=fixture(t->live.word[RP_DEVICE]==0x11000e);
    struct d11_sample ram=baseline_sample(1,2);
    if(!stable(t,&base,fault) ||
       !full_reset_evidence(&t->owner,1,t->live.word[RESET_EVIDENCE]) ||
       !recovery_sample(&t->owner,baseline_sample(1,1)) || !recovery_sample(&t->owner,ram) ||
       !recovery_begin(&t->owner,!(t->live.word[COMMAND]&4),t->live.word[DRAIN]))goto stop;
    uint64_t now=0;
    for(unsigned phase=0;phase<2;phase++) {
        struct d11_guard g={.stage=phase?D11_IOST:D11_START,.second=phase,.start=now,.now=now};
        for(unsigned i=phase?0:1;i<LENGTH;i++) {
            if(!phase && i==2)continue; /* reset still asserted at first entry */
            struct request r=script[i];
            unsigned *cell=slot(&ram,r.offset);
            if(!cell || !stable(t,&base,fault))goto stop;
            uint64_t ticket=d11_issue(&g,now);
            if(!ticket)goto stop;
            t->issued++;
            unsigned value=r.store?r.value:*cell;
            if(t->issued==fault.bad)value^=0x80000000u;
            if(!d11_check(&g,r.offset,4,r.store,value,false))goto stop;
            if(r.store) {
                t->owner.exposed=true;
                *cell=value;
                t->stores++;
            }
            now+=t->issued==fault.late?D11_LIMIT_US+1:10;
            if(!d11_complete(&g,ticket,now) || !stable(t,&base,fault))goto stop;
        }
        if(g.stage!=D11_DONE || g.pending)goto stop;
    }
    if(!stable(t,&base,fault))goto stop;
    return true; /* terminal observation only, before MAC, queues or DMA */
stop:
    quarantine(&t->owner);
    return false;
}

static void refused(struct trial t,struct fault fault,unsigned issued) {
    assert(!replay(&t,fault) && t.issued==issued && t.owner.state==NEED_RESET);
    assert(!replay(&t,(struct fault){0}) && t.issued==issued);
}

int main(void) {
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
                refused(start,(struct fault){c,f,UINT32_C(1)<<b,0,0},issued);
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
        /* Same-bit recurrence cannot be distinguished by equality. */
        start.live.word[UE]|=0x8000;
        assert(replay(&start,(struct fault){0}));
    }
    printf("PASS both inherited baselines, %u bit faults, %u late/invalid operations\n",cases,4*OPS);
}
