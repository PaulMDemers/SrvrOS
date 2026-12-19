/* Opt-in connected Home comparison. The controller alone advances the
 * windows. The network worker reads only the published policy bit. No
 * console traffic, provider callbacks or storage operations during a sample. */
enum { CONNECTED_PHASES=4, CONNECTED_SAMPLES=25 };
struct connected_point {
    uint64_t us,polls,packets,beacons,aperf,mperf;
    struct scheduler_stats cpu;
};
struct connected_window {
    struct connected_point first,last;
    uint64_t samples,uj,us,core,package2,package3,mhz;
};
static struct {
    bool adaptive,invalid;
    unsigned phase,settle;
    uint64_t epoch,check_at,sample,sampled_us;
    struct connected_window window[CONNECTED_PHASES];
} comparison;

#ifdef SRVROS_AIR72_IDLE
#define CONNECTED_POLICY "boot_c3"
#elif defined(SRVROS_AIR72_PARK)
#define CONNECTED_POLICY "park_c3"
#else
#define CONNECTED_POLICY "adaptive"
#endif
static bool bcm_discharge;
static bool comparison_phase(unsigned i) { return !bcm_discharge && (i==1 || i==2); }

#ifdef SRVROS_AIR72_PARK
#ifdef SRVROS_AIR72_RC6
extern bool intel_air72_rc6_edge(unsigned phase,bool end);
extern void intel_air72_rc6_report(void);
#endif
static bool connected_edge(unsigned phase,bool end) {
#ifdef SRVROS_AIR72_RC6
    if(!intel_air72_rc6_edge(phase,end))return false;
#endif
    return air72_park_edge(phase,end);
}
#endif

static void connected_reject(void) {
#ifdef SRVROS_AIR72_IDLE
    air72_idle_cancel();
#endif
    comparison.invalid=true;
    __atomic_store_n(&comparison.adaptive,false,__ATOMIC_RELEASE);
}

static void connected_observe(uint64_t epoch,uint64_t polls,uint64_t packets,uint64_t beacons) {
    static struct power_snapshot power;
    if(!epoch || (comparison.epoch && epoch!=comparison.epoch)) {
        connected_reject();
        return;
    }
    if(comparison.invalid || comparison.phase>=CONNECTED_PHASES)return;
    uint64_t now=timer_monotonic_us();
    if(now<comparison.check_at)return;
    comparison.check_at=now+100000;
    power_status(&power);
    if(power.state!=POWER_ACTIVE || (power.flags&POWER_STALE)) {
        connected_reject();
        return;
    }
    if(!comparison.epoch) {
        comparison.epoch=epoch;
        comparison.settle=bcm_discharge?25:10;
    } else if(power.samples==comparison.sample)return;
    struct connected_point point={.us=now,.polls=polls,.packets=packets,.beacons=beacons};
    point.aperf=power.raw.aperf;
    point.mperf=power.raw.mperf;
    scheduler_snapshot(&point.cpu);
    struct connected_window *w=&comparison.window[comparison.phase];
    if(comparison.settle) {
        --comparison.settle;
        w->first=w->last=point;
#ifdef SRVROS_AIR72_PARK
        if(!comparison.settle && !connected_edge(comparison.phase,false))connected_reject();
#endif
    } else {
        const struct power_idle_snapshot *i=&power.idle;
        if(power.samples!=comparison.sample+1 || !(power.flags&POWER_ENERGY_VALID) ||
           !(power.flags&POWER_FREQUENCY_VALID) || !power.nominal_mhz ||
           point.aperf<w->last.aperf || point.mperf<=w->last.mperf ||
           point.aperf-w->first.aperf>UINT64_MAX/power.nominal_mhz ||
           power.interval_us<800000 || power.interval_us>1500000 ||
           power.sampled_us!=comparison.sampled_us+power.interval_us ||
           i->valid!=POWER_IDLE_BROADWELL_MASK || i->interval_us!=power.interval_us ||
           !i->interval_tsc || point.us<=w->last.us || polls<=w->last.polls ||
           packets<w->last.packets || beacons<w->last.beacons ||
           point.cpu.switches<w->last.cpu.switches || point.cpu.sampled_ticks<=w->last.cpu.sampled_ticks ||
           point.cpu.idle_ticks<w->last.cpu.idle_ticks) {
            connected_reject();
            return;
        }
        w->last=point;
        w->uj+=power.package_uj;
        w->us+=power.interval_us;
        for(unsigned j=0;j<3;j++)w->core+=i->basis_points[j];
        w->package2+=i->basis_points[3];
        w->package3+=i->basis_points[4];
        if(++w->samples==CONNECTED_SAMPLES) {
            w->mhz=(point.aperf-w->first.aperf)*power.nominal_mhz/(point.mperf-w->first.mperf);
#ifdef SRVROS_AIR72_PARK
            if(!connected_edge(comparison.phase,true)) {
                connected_reject();
                return;
            }
#endif
            ++comparison.phase;
            /* The timed discharge desktop changes PWM only between
             * windows 0/1 and 2/3. Keep both middle windows at one duty.
             * Verify the actual transition brackets after collection. */
            comparison.settle=bcm_discharge && (comparison.phase==1 || comparison.phase==3)?16:3;
#ifndef SRVROS_AIR72_PARK
            __atomic_store_n(&comparison.adaptive,comparison_phase(comparison.phase),__ATOMIC_RELEASE);
#endif
        }
    }
    comparison.sample=power.samples;
    comparison.sampled_us=power.sampled_us;
}

static void connected_report(void) {
#ifdef SRVROS_AIR72_RC6
    intel_air72_rc6_report();
#endif
    for(unsigned j=0;j<comparison.phase;j++) {
        const struct connected_window *w=&comparison.window[j];
        const struct connected_point *a=&w->first,*b=&w->last;
        console_printf("air72-power: phase=%u " CONNECTED_POLICY "=%u samples=%u us=%u energy_us=%u uj=%u polls=%u packets=%u beacons=%u ticks=%u idle=%u switches=%u active_mhz=%u core_c3plus_bp=%u pkg_c2_bp=%u pkg_c3_bp=%u\n",
            (uint64_t)j,(uint64_t)comparison_phase(j),w->samples,b->us-a->us,w->us,w->uj,
            b->polls-a->polls,b->packets-a->packets,b->beacons-a->beacons,
            b->cpu.sampled_ticks-a->cpu.sampled_ticks,b->cpu.idle_ticks-a->cpu.idle_ticks,
            b->cpu.switches-a->cpu.switches,w->mhz,w->core/w->samples,w->package2/w->samples,w->package3/w->samples);
    }
    console_printf("air72-power: windows=%u invalid=%u\n",(uint64_t)comparison.phase,(uint64_t)comparison.invalid);
}
