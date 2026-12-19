/* Only the connected controller copies cached samples. No SMC transactions,
 * log output or filesystem access in the network polling path. */
static struct {
    bool started,overflow;
    uint64_t next;
    unsigned count;
    struct {
        uint64_t generation,start,end,voltage,charge;
        int64_t current;
        unsigned soc,ac;
    } rows[128];
} discharge;

static void discharge_observe(void) {
    uint64_t now=timer_monotonic_us();
    if(!discharge.started || now<discharge.next)return;
    discharge.next=now+100000;
    struct battery_service_status b;
    smc_battery_status(&b);
    const struct sbs_snapshot *s=&b.sample;
    if(b.state!=BATTERY_SERVICE_ACTIVE || !(b.flags&BATTERY_CACHE_FRESH) ||
       s->capacity_unit!=SBS_CAPACITY_UAH || !s->generation ||
       (discharge.count && discharge.rows[discharge.count-1].generation==s->generation))return;
    if(discharge.count>=sizeof discharge.rows/sizeof discharge.rows[0]) {
        discharge.overflow=true;
        return;
    }
    discharge.rows[discharge.count++]=(__typeof__(discharge.rows[0])){
        .generation=s->generation,.start=s->started_us,.end=s->completed_us,
        .voltage=s->voltage_uv,.current=s->current_ua,.charge=s->remaining_capacity,
        .soc=s->relative_soc,.ac=!!(b.flags&BATTERY_CACHE_AC_PRESENT)};
}

/* The controller has returned and cannot append another row. Preserve
 * rejected or torn reads as generation gaps rather than bridging them. */
static bool discharge_finish(void) {
    bool stopped=!discharge.started || smc_quiesce();
    struct battery_service_status b;
    smc_battery_status(&b);
    for(unsigned i=0;i<discharge.count;i++) {
        const __typeof__(discharge.rows[0]) *s=&discharge.rows[i];
        console_printf("air72-pack: gen=%u start=%u end=%u ac=%u uv=%u ua=%d uah=%u soc=%u\n",
            s->generation,s->start,s->end,(uint64_t)s->ac,s->voltage,s->current,s->charge,(uint64_t)s->soc);
    }
    for(unsigned i=0;i<comparison.phase;i++)
        console_printf("air72-pack-window: phase=%u start=%u end=%u\n",
            (uint64_t)i,comparison.window[i].first.us,comparison.window[i].last.us);
    console_printf("air72-pack-result: started=%u stopped=%u rows=%u overflow=%u attempts=%u rejected=%u error=%u\n",
        (uint64_t)discharge.started,(uint64_t)stopped,(uint64_t)discharge.count,
        (uint64_t)discharge.overflow,b.attempts,b.rejected,(uint64_t)b.error);
    return stopped;
}
