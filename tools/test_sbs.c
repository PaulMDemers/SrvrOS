#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <srvros/sbs_sample.h>
#include "sbs_fixture.h"
static int run(struct sbs_sampler *s,uint64_t *now) {
    int r=0;for(unsigned i=0;i<30000&&!r;i++) { *now+=100;r=sbs_sample_poll(s,*now); }return r;
}
int main(void) {
    struct sbs_sampler s;struct ec_transport e;struct battery b;uint64_t now=100;
    setup(&s,&e,&b);assert(!sbs_sample_fresh(&s,now,1000000));
    assert(sbs_sample_begin(&s,&e,0x20,now));assert(!sbs_sample_begin(&s,&e,0x20,now));
    assert(run(&s,&now)==1 && b.transactions==SBS_WORD_COUNT && s.sample.generation==1);
    struct sbs_snapshot *p=&s.sample;
    assert(p->voltage_uv==12000000 && p->current_ua==-250000 && p->temperature_mc==24950);
    assert(p->relative_soc==86 && p->remaining_capacity==4300000 && p->full_capacity==5000000 && p->design_capacity==6000000);
    assert(p->capacity_unit==SBS_CAPACITY_UAH && (p->valid&SBS_VALID_TIME_EMPTY) && !(p->valid&SBS_VALID_TIME_FULL));
    assert(sbs_sample_fresh(&s,now,0) && !sbs_sample_fresh(&s,now+1,0) && !sbs_sample_fresh(&s,now-1,100));
    /* Full is a reported flag; it does not change an independently reported 86%. */
    b.words[22]=0xa0;b.words[10]=0;
    assert(sbs_sample_begin(&s,&e,0x20,now) && run(&s,&now)==1);
    assert(p->relative_soc==86 && p->current_ua==0 && p->status==0xa0 && p->generation==2);
    b.words[3]=0x8000;b.words[0x1a]=0x3231;b.words[10]=0x8000;
    assert(sbs_sample_begin(&s,&e,0x20,now) && run(&s,&now)==1);
    assert(p->capacity_unit==SBS_CAPACITY_UWH && p->current_ua==-32768000000ll && p->voltage_uv==1200000000ull);
    assert(p->remaining_capacity==4300000000000ull);
    /* No clamp or made-up percentage for invalid fields/scales. */
    b.words[13]=101;b.words[0x1a]=0x4431;b.words[18]=65535;
    assert(sbs_sample_begin(&s,&e,0x20,now) && run(&s,&now)==1);
    assert(p->relative_soc==101 && !(p->valid&(SBS_VALID_SOC|SBS_VALID_VOLTAGE|SBS_VALID_CURRENT|SBS_VALID_CAPACITY|SBS_VALID_TIME_EMPTY)));
    b.words[22]=0x40;assert(sbs_sample_begin(&s,&e,0x20,now) && run(&s,&now)==1);assert(!p->valid);
    b.words[22]=0x81;assert(sbs_sample_begin(&s,&e,0x20,now) && run(&s,&now)==1);assert(!p->valid);
    struct sbs_snapshot last=s.sample;
    b.change_mode=true;assert(sbs_sample_begin(&s,&e,0x20,now) && run(&s,&now)==-1);
    assert(s.error==SBS_CHANGED_MODE&&!s.current&&!e.poisoned&&!memcmp(&last,&s.sample,sizeof(last)));
    b.change_mode=false;b.stall=true;assert(sbs_sample_begin(&s,&e,0x20,now) && run(&s,&now)==-1);
    assert(s.error==SBS_TRANSPORT&&e.poisoned&&!s.current&&!memcmp(&last,&s.sample,sizeof(last)));
    assert(!sbs_sample_begin(&s,&e,0x20,now));
    setup(&s,&e,&b);assert(sbs_sample_begin(&s,&e,0x20,now));assert(!sbs_sample_poll(&s,now));sbs_sample_cancel(&s);
    assert(s.error==SBS_CANCELED&&e.poisoned&&!s.current);
    assert(s.failure.valid&&!s.failure.time_valid&&s.failure.reason==SBS_CANCELED&&s.failure.waiting&&s.failure.active);
    setup(&s,&e,&b);assert(sbs_sample_begin(&s,&e,0x20,now));assert(!sbs_sample_poll(&s,now));assert(sbs_sample_poll(&s,now-1)==-1&&s.error==SBS_CLOCK&&e.poisoned);
    setup(&s,&e,&b);assert(sbs_sample_begin(&s,&e,0x20,now));assert(!sbs_sample_poll(&s,now));assert(sbs_sample_poll(&s,now+20000000)==-1&&s.error==SBS_DEADLINE&&e.poisoned);
    assert(s.failure.valid&&s.failure.time_valid&&s.failure.at_us==now+20000000&&s.failure.max_poll_gap_us==20000000&&s.failure.waiting);
    struct sbs_failure first=s.failure;assert(sbs_sample_poll(&s,now+30000000)==-1&&!memcmp(&first,&s.failure,sizeof(first)));
    assert(!sbs_sample_begin(&s,&e,0x20,now+30000000)&&!memcmp(&first,&s.failure,sizeof(first)));
    setup(&s,&e,&b);assert(sbs_sample_begin(&s,&e,0x20,now));s.polls=100000;assert(sbs_sample_poll(&s,now)==-1&&s.error==SBS_POLL_LIMIT);
    assert(s.failure.polls==100001&&s.failure.reason==SBS_POLL_LIMIT&&!e.poisoned);
    /* Successful new attempts reset only observation state, never last-good. */
    assert(sbs_sample_begin(&s,&e,0x20,now)&&!s.failure.valid&&s.max_poll_gap_us==0);
    puts("sbs: PASS bounded read-only EC/SMBus pipeline, signed/scaled units, capacity modes, independent full/SOC, invalid fields, sample age, last-good retention, mode races, timeout/cancel/clock quarantine");
}
