#include <assert.h>
#include <stdio.h>
#include <srvros/power.h>
#include <srvros/battery_service.h>
#include <srvros/scheduler.h>

static struct power_snapshot sample;
static uint64_t now,polls;
static unsigned lines;
static uint64_t timer_monotonic_us(void) { return now; }
void scheduler_snapshot(struct scheduler_stats *s) {
    s->sampled_ticks=now/10000;
    s->idle_ticks=s->sampled_ticks-1;
    s->switches=polls*3;
}
void power_status(struct power_snapshot *p) { *p=sample; }
static void console_printf(const char *fmt,...) { assert(fmt);lines++; }
#ifdef SRVROS_AIR72_PARK
static unsigned edges,failed_edge=8;
static bool air72_park_edge(unsigned phase,bool end) {
    assert(edges==phase*2+end);
    return edges++!=failed_edge;
}
#endif
#include "../kernel/src/air72_connected_power.inc"

static struct battery_service_status gauge;
static bool stopped;
static void smc_battery_status(struct battery_service_status *b) { *b=gauge; }
static bool smc_quiesce(void) { return stopped; }
#include "../kernel/src/air72_discharge.inc"

static void test_discharge(void) {
    gauge.state=BATTERY_SERVICE_ACTIVE;
    gauge.flags=BATTERY_CACHE_VALID|BATTERY_CACHE_FRESH;
    gauge.sample=(struct sbs_snapshot){.generation=1,.capacity_unit=SBS_CAPACITY_UAH,
        .voltage_uv=7900000,.current_ua=-755000,.relative_soc=87};
    discharge_observe();
    assert(!discharge.count);
    discharge.started=true;
    discharge_observe();
    assert(discharge.count==1 && discharge.rows[0].current==-755000 && !discharge.rows[0].ac);
    now+=200000;
    discharge_observe();
    assert(discharge.count==1);
    gauge.flags=BATTERY_CACHE_STALE|BATTERY_CACHE_VALID;
    ++gauge.sample.generation;
    now+=200000;
    discharge_observe();
    assert(discharge.count==1);
    gauge.flags=BATTERY_CACHE_VALID|BATTERY_CACHE_FRESH|BATTERY_CACHE_AC_PRESENT;
    now+=200000;
    discharge_observe();
    assert(discharge.count==2 && discharge.rows[1].ac);
    discharge.count=128;
    now+=200000;
    discharge_observe();
    assert(discharge.count==128 && discharge.overflow);
    assert(!discharge_finish());
    stopped=true;
    assert(discharge_finish());
}

static void turn(void) {
    sample.samples++;
    sample.raw.aperf+=300;sample.raw.mperf+=200;
    now+=1000000;
    sample.sampled_us=now;
    polls+=comparison.adaptive?34:100;
    connected_observe(1,polls,3,now/100000);
    /* Duplicate reads between service updates cannot advance a window. */
    now+=200000;
    connected_observe(1,polls,3,now/100000);
    now-=200000;
}

int main(void) {
    sample=(struct power_snapshot){.state=POWER_ACTIVE,.flags=POWER_ENERGY_VALID|POWER_FREQUENCY_VALID,.nominal_mhz=2200,
        .interval_us=1000000,.package_uj=3500000,
        .idle={.valid=POWER_IDLE_BROADWELL_MASK,.interval_us=1000000,.interval_tsc=2200000000,
               .basis_points={4000,100,2000,300,0}}};
    for(unsigned j=0;j<10;j++)turn();
    assert(!comparison.invalid && !comparison.phase && !comparison.settle);
    struct power_snapshot good=sample;
    for(unsigned i=0;i<7;i++) {
        comparison.invalid=false;
        sample=good;
        switch(i) {
            case 0: sample.samples++;break;
            case 1: sample.flags=POWER_STALE;break;
            case 2: sample.idle.valid=0;break;
            case 3: sample.flags=POWER_FREQUENCY_VALID;break;
            case 4: sample.interval_us=1400000;break;
            case 5: sample.state=POWER_UNAVAILABLE;break;
            case 6: sample.idle.interval_tsc=0;break;
        }
        turn();
        assert(comparison.invalid && !comparison.adaptive && !comparison.window[0].samples);
        now=good.sampled_us;polls=1000;comparison.check_at=0;
    }
    sample=good;
    comparison.invalid=false;
    for(unsigned i=0;i<4;i++) {
#ifdef SRVROS_AIR72_PARK
        bool adaptive=false;
#else
        bool adaptive=i==1 || i==2;
#endif
        assert(comparison.adaptive==adaptive);
        for(unsigned j=0;j<25+(i?3u:0u);j++)turn();
        const struct connected_window *w=&comparison.window[i];
        assert(!comparison.invalid && comparison.phase==i+1 && w->samples==25);
        assert(w->us==25000000 && w->uj==87500000 && w->core==25*6100 && w->mhz==3300);
        assert(w->last.polls-w->first.polls==25*(adaptive?34:100));
    }
#ifdef SRVROS_AIR72_PARK
    assert(edges==8);
#endif
    connected_report();
    assert(lines==5 && !comparison.adaptive);
    connected_observe(2,polls,3,0);
    assert(comparison.invalid);
#ifdef SRVROS_AIR72_PARK
    /* A failed begin or end acknowledgement cannot publish a window. */
    for(unsigned fail=0;fail<2;fail++) {
        edges=0;
        comparison=(__typeof__(comparison)){0};
        for(unsigned i=0;i<(fail?34u:9u);i++)turn();
        failed_edge=fail;
        turn();
        assert(comparison.invalid && !comparison.phase && !comparison.adaptive);
    }
#endif
#ifndef SRVROS_AIR72_PARK
    comparison=(__typeof__(comparison)){0};
    bcm_discharge=true;
    for(unsigned j=0;j<25+100+16+3+16;j++) {
        turn();
        assert(!comparison.adaptive && !comparison.invalid);
    }
    assert(comparison.phase==4 && comparison.window[0].first.us+135000000==comparison.window[3].last.us);
    for(unsigned i=1;i<4;i++)assert(comparison.window[i].first.us-
        comparison.window[i-1].last.us==(i==2?3000000:16000000));
#endif
    test_discharge();
    puts("air72-connected-power: PASS matched windows, discontinuities, missing telemetry and epoch change");
}
