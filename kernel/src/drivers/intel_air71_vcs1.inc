/* Isolated EFI timer comparison. No reset, submission or RC policy store.
 * Every pair follows a complete wake close under the SAME display/HDA lease.
 * Samples zero and one predate the audio exclusion and are not compared. */
static struct {
    unsigned writes, leases, stores;
    uint32_t original, applied, persisted, restored;
    bool complete;
} vcs1;

static bool vcs1_inputs(const struct intel_completion_result *c)
{
    if (!idle_config.seen || !idle_config.held || idle_config.ctl!=0x90040000 ||
        idle_config.target!=0x40000 || idle_config.threshold!=625 ||
        !c->complete || !c->stable || c->pending || c->flip_wait ||
        c->tlb_pending || c->parser_idle!=3 || air_rc6_count!=2) return false;
    for (unsigned n=0;n<2;n++) {
        if (!traffic_samples[n].valid) return false;
        const uint32_t *w=traffic_samples[n].words;
        for (unsigned i=0;i<5;i++)
            if (w[5+i]!=(i==PARK_VCS1 ? PARK_VCS1_INHERITED : PARK_MAX_IDLE)) return false;
        if (!(w[13]&1)) return false;
        for (unsigned i=14;i<18;i++) if (w[i]&0xff0000u) return false;
    }
    return true;
}

static bool vcs1_profile(const struct intel_completion_result *c)
{
    return !c->enabled && vcs1_inputs(c);
}

static bool vcs1_owner(struct wake_adapter *a,struct intel_gt_access *g)
{
    return joint.wake==a && joint.scope.gpu==g && joint.scope.state==IHG_ACTIVE &&
        !a->uncertain && !g->borrows && !g->dependents && intel_gt_access_check(g) &&
        air_idle_port(a,PARK_VCS1);
}

static bool vcs1_close(struct intel_gt_access *g)
{
    bool ok=intel_gt_access_close(g);
    vcs1.writes+=g->writes;
    if (!ok || g->writes!=3 || g->write_attempts!=3 || g->reason ||
        g->state!=GT_ACCESS_CLOSED || g->pinned || (g->requests&0xffff) || g->ack) return false;
    vcs1.leases++;
    return true;
}

#ifdef SRVROS_AIR71_JOINT_IDLE
extern bool air_joint_start(const char *);
extern bool air_joint_window(unsigned,uint64_t *);
extern bool air_joint_stop(uint64_t *);
static uint64_t windows[3][8],stats[5];
static bool cpu_clean;
static bool vcs1_pair(struct wake_adapter *a,unsigned first)
{
    if(first==2) {
#ifdef SRVROS_INTEL_DISPLAY_HOST_TEST
        if(!air_joint_start(NULL))return false;
#else
        if(!air_joint_start(executable_cmdline_request.response->cmdline))return false;
#endif
    }
    return air_rc6_sample(a,first,0,wake_guard) && air_joint_window(first/2-1,windows[first/2-1]) &&
           air_rc6_sample(a,first+1,0,wake_guard);
}
#elif defined(SRVROS_AIR71_VCS1_RTC)
extern bool air_vcs1_ready(void);
extern bool air_vcs1_waits(uint64_t);
static bool vcs1_pair(struct wake_adapter *a,unsigned first)
{
    if(first!=4)return air_rc6_pair(a,first);
    /* The graphics owner retains the read-only RC6 page across the waits.
     * No second mapping or forcewake inside the CPU interval. */
    return wake_pages[2]==0x138000 && air_rc6_sample(a,4,0,wake_guard) &&
           air_vcs1_waits(WAKE_VA+8192) && air_rc6_sample(a,5,0,wake_guard);
}
#else
#define vcs1_pair air_rc6_pair
#endif

#ifdef SRVROS_AIR71_BCS_IDLE
#include "air71_bcs_idle.inc"
#endif
static bool vcs1_run(struct wake_adapter *a,struct intel_gt_access *g,
                     const struct intel_completion_result *c,unsigned grants)
{
    (void)air_idle_trial; /* The five-engine post-reset experiment stays disabled. */
#ifdef SRVROS_AIR71_BCS_IDLE
    bool ready=grants==GT_ACCESS_REQUIRED && air_bcs_handoff(a,g,c);
    if(a->uncertain)goto retained;
#else
    bool ready=grants==GT_ACCESS_REQUIRED && vcs1_profile(c);
#ifdef SRVROS_AIR71_PCH
    ready=ready && bcs_matches(c);
#endif
#endif
    if (!vcs1_close(g)) goto retained;
    if (!ready || !vcs1_pair(a,2) || !intel_window_handoff_revalidate(joint.snapshot)) return true;
    if (!intel_gt_access_open_with_guarded_snapshot(g,&a->fw.gt.token,grants,g->io) ||
        !vcs1_owner(a,g)) goto retained;
    bool match=true;
    for (unsigned i=0;i<5;i++) {
        if (!air_idle_port(a,i)) goto retained;
        uint32_t value=air_idle_load(i);
        if (i==PARK_VCS1) vcs1.original=value;
        if (value!=traffic_samples[1].words[5+i]) match=false;
    }
#ifndef SRVROS_INTEL_DISPLAY_HOST_TEST
    if (bootstrap_smi_count(BOOT_SMI_START)!=air_boot.seed_smi) match=false;
#endif
#ifdef SRVROS_AIR71_VCS1_RTC
    if(!air_vcs1_ready())match=false;
#endif
    if (!match) return vcs1_close(g);
    if (!vcs1_owner(a,g)) goto retained;
    if (air_idle_load(PARK_VCS1)!=PARK_VCS1_INHERITED) return vcs1_close(g);
    vcs1.stores++;
    air_idle_store(PARK_VCS1,PARK_MAX_IDLE);
    vcs1.applied=air_idle_load(PARK_VCS1);
    bool sampled=false;
    if (vcs1.applied==PARK_MAX_IDLE) {
        if (!vcs1_close(g)) goto retained;
        sampled=vcs1_pair(a,4);
        /* A missed sample still requires a new guarded lease and rollback. */
        if (!intel_gt_access_open_with_guarded_snapshot(g,&a->fw.gt.token,grants,g->io)) goto retained;
    }
    if (!vcs1_owner(a,g)) goto retained;
    vcs1.persisted=air_idle_load(PARK_VCS1);
    if (vcs1.persisted!=PARK_MAX_IDLE && vcs1.persisted!=vcs1.original) goto retained;
    if (vcs1.persisted==PARK_MAX_IDLE) {
        vcs1.stores++;
        air_idle_store(PARK_VCS1,vcs1.original);
    }
    vcs1.restored=air_idle_load(PARK_VCS1);
    if (vcs1.restored!=vcs1.original || !vcs1_close(g)) goto retained;
    vcs1.complete=sampled && vcs1.persisted==PARK_MAX_IDLE && vcs1.stores==2 &&
        vcs1.leases==3 && vcs1.writes==9 && vcs1_pair(a,6) &&
        intel_window_handoff_revalidate(joint.snapshot);
#ifndef SRVROS_INTEL_DISPLAY_HOST_TEST
    if (bootstrap_smi_count(BOOT_SMI_START)!=air_boot.seed_smi) vcs1.complete=false;
#endif
    return true;
retained:
    a->uncertain=true;
    return false;
}

static void vcs1_report(void)
{
    console_printf("air71-vcs1: original=%u applied=%u persisted=%u restored=%u stores=%u leases=%u wake_writes=%u complete=%u\n",
        (uint64_t)vcs1.original,(uint64_t)vcs1.applied,(uint64_t)vcs1.persisted,
        (uint64_t)vcs1.restored,(uint64_t)vcs1.stores,(uint64_t)vcs1.leases,
        (uint64_t)vcs1.writes,(uint64_t)vcs1.complete);
    for (unsigned i=2;i<air_rc6_count;i++) {
        const struct air_rc6_point *s=&air_rc6_samples[i];
        console_printf("air71-cold: n=%u begin=%u end=%u status=%u ticks=%u plane=%u programmed=%u live=%u\n",
            (uint64_t)(i-2),s->power.begin_us,s->power.end_us,(uint64_t)s->power.core_status,
            (uint64_t)s->power.residency,(uint64_t)s->plane,(uint64_t)s->programmed,(uint64_t)s->live);
    }
#ifdef SRVROS_AIR71_JOINT_IDLE
    console_printf("air71-combined: rounds=%u retired=%u irqs=%u period=%u fault=%u clean=%u\n",
        stats[0],stats[1],stats[2],stats[3],stats[4],(uint64_t)cpu_clean);
    for(unsigned n=0;n<3;n++) {
        uint64_t *v=windows[n];
        console_printf("air71-package: n=%u begin=%u end=%u tsc=%u c2=%u c3=%u core0=%u peer_tsc=%u core2=%u\n",
            (uint64_t)n,v[0],v[1],v[2],v[3],v[4],v[5],v[6],v[7]);
    }
#endif
}
