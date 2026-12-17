#include "../kernel/src/air71_cpu_wake.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void test_preidle(void) {
    struct preidle_counts p={.phase=PRE_FIRST,.owner=11,.target=12};
    struct tick_observation o={.timer=true,.now=11,.nearest=12,.owner=11,.net=true};
    preidle_tick(&p,&o);
    assert(p.busy==1 && p.phase==PRE_NONE);
    p.phase=PRE_FIRST;o.net=false;o.sleep_due=true;
    preidle_tick(&p,&o);
    assert(p.changed==1 && !p.clear);
    p.phase=PRE_FIRST;o.sleep_due=false;o.owner=12;
    preidle_tick(&p,&o);
    assert(p.changed==2 && !p.clear);
    p.phase=PRE_FIRST;o.owner=11;
    preidle_tick(&p,&o);
    assert(p.clear==1 && p.phase==PRE_RECHECK);
    o.now=12;o.preidle_expired=true;
    preidle_tick(&p,&o); /* No return to HLT between ticks. */
    assert(p.wrong_tick==1 && !p.matched);
    p.phase=PRE_SECOND;o.preidle_expired=false;
    preidle_tick(&p,&o);
    assert(p.changed==3 && !p.matched);
    p.phase=PRE_FIRST;
    preidle_cancel(&p,&p.interrupted);
    preidle_cancel(&p,&p.interrupted);
    assert(p.interrupted==1 && p.phase==PRE_NONE);
    p.phase=PRE_SECOND;
    preidle_cancel(&p,&p.switched);
    assert(p.switched==1 && p.phase==PRE_NONE);
    puts("PASS pre-idle cancellation, owner change and missing re-entry checks");
}

static void test_forecast(void) {
    struct forecast_counts f={0};
    struct tick_observation o={.timer=true,.now=10,.nearest=12,.owner=9,.stamp_us=100000};
    forecast_tick(&f,&o);
    assert(f.gap[1]==1 && f.target==12 && f.issued==1);
    o.now++;o.stamp_us+=10002;
    forecast_tick(&f,&o);
    assert(f.gap[0]==1 && f.issued==1 && f.start_tick==10);
    o.now++;o.stamp_us+=10001;o.other_due=o.target_expired=true;o.nearest=0;
    forecast_tick(&f,&o);
    assert(!f.target && f.timed==1 && f.error_sum==3 && f.max_late==3 && !f.over_ms);
    o=(struct tick_observation){.timer=true,.now=14,.nearest=15,.owner=8,.stamp_us=140000};
    forecast_tick(&f,&o);
    o.now++;o.other_due=true;
    forecast_tick(&f,&o);
    assert(f.changed==1 && !f.target); /* Same tick, different waiter. */
    o=(struct tick_observation){.timer=true,.now=20,.nearest=26,.stamp_us=200000};
    forecast_tick(&f,&o);
    forecast_interrupt(&f);
    forecast_interrupt(&f);
    assert(f.interrupted==1 && f.farther==1 && f.max_gap==6 && !f.target);
    forecast_tick(&f,&o);
    o.ready=true;
    forecast_tick(&f,&o);
    assert(f.busy==1 && !f.target);
    o.ready=false;
    forecast_tick(&f,&o);
    o.now=27;o.nearest=0;
    forecast_tick(&f,&o);
    assert(f.late==1 && f.absent==1 && !f.target);
    o.nearest=28;o.stamp_us=270000;
    forecast_tick(&f,&o);
    o.now++;o.other_due=o.target_expired=true;o.stamp_us=278999;
    forecast_tick(&f,&o);
    assert(f.max_early==1001 && f.over_ms==1 && f.error_sum==1004);
    assert(f.issued==f.matched+f.interrupted+f.busy+f.changed+f.late);
    puts("PASS forecast distances, competing wakes, expiry identity and reference error");
}

int main(int argc, char **argv) {
    test_forecast();
    test_preidle();
    struct tick_counts counts={0};
    struct tick_observation o={0};
    tick_classify(&counts,&o);
    assert(!counts.clear);
    o.timer=true;
    tick_deadline(&o,100,104,false);
    tick_classify(&counts,&o);
    assert(counts.clear==1 && counts.clear_long==1);
    tick_deadline(&o,100,100,true);
    tick_classify(&counts,&o);
    tick_deadline(&o,100,103,false);
    tick_classify(&counts,&o);
    assert(counts.sleep_only==2 && counts.sleep_long==1);
    tick_deadline(&o,100,100,false);
    tick_classify(&counts,&o);
    o=(struct tick_observation){.timer=true};
    tick_deadline(&o,100,99,true);
    tick_classify(&counts,&o);
    assert(counts.other_due==2);
    o.net=o.io=o.ready=true;
    tick_classify(&counts,&o);
    assert(counts.veto==1 && counts.net==1 && counts.io==1 && counts.ready==1);
    struct wake_counts c={0};
    for(unsigned i=0;i<256;i++) {
        wake_record(&c,i,3,42,42);
        wake_record(&c,i,0,41,42);
        wake_record(&c,i,0,42,42);
    }
    for(unsigned i=0;i<17;i++) assert(c.lines[i]==1);
    wake_record(&c,32,8,42,42);
    assert(c.lines[0]==2 && c.lines[1]==1);
    uint8_t data[]={0,8,0,0,1,0,0,0, 0,8,1,2,1,0,0,0, 0,8,2,255,0,0,0,0};
    struct wake_inventory m=wake_inventory(data,sizeof(data));
    assert(m.valid && m.enabled==5 && m.disabled==1);
    assert(!wake_inventory(data,sizeof(data)-1).valid);
    data[11]=0;assert(!wake_inventory(data,sizeof(data)).valid);
    data[11]=32;assert(!wake_inventory(data,sizeof(data)).valid);
    data[0]=9;assert(!wake_inventory(data,sizeof(data)).valid);
    data[0]=0;data[1]=0;assert(!wake_inventory(data,sizeof(data)).valid);
    if(argc==2) {
        FILE *f=fopen(argv[1],"rb");assert(f);
        uint8_t table[4096];size_t n=fread(table,1,sizeof(table),f);fclose(f);
        assert(n>44 && n<sizeof(table) && !memcmp(table,"APIC",4));
        m=wake_inventory(table+44,n-44);
        assert(m.valid && m.enabled==15 && m.disabled==4);
    }
    puts("PASS HLT resume filtering, IRQ slots and MADT inventory");
}
