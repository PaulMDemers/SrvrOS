#include <assert.h>
#include <stdio.h>
#include <srvros/power.h>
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
    puts("air72-connected-power: PASS matched windows, discontinuities, missing telemetry and epoch change");
}
