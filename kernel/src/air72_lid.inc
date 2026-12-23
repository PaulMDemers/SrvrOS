/* Air7,2 connected idle, CPU0 only. No firmware transition or PCI power
 * changes. The same session, SMC transport and presentation owner survive. */
#include <srvros/idle_audit.h>
#include <srvros/battery_service.h>
#include <srvros/keyboard.h>
static struct {
    bool armed,pending;
    uint64_t cycles,last_open;
} air_lid_session;

static bool air_lid_wait(void) {
    static struct scheduler_wait_queue wait;
    uint64_t tick=timer_ticks()+5;
    return scheduler_wait_timeout(&wait,bcm_home_due,&tick,tick);
}

static bool air_light_set(int target) {
    if(smc_air62_slider(-1)!=target && smc_air62_slider(target)!=target)return false;
    for(unsigned i=0;i<25;i++) {
        struct air72_lid_status lid;
        if(!smc_air72_lid_status(&lid))return false;
        if(!lid.light_busy)return smc_air62_slider(-1)==target;
        if(!air_lid_wait())break;
    }
    return false;
}

#ifdef SRVROS_AIR72_S3_HOME
/* LKSB is write-only. Preserve the last completed command while Home
 * is frozen. An untouched keyboard has no known level to restore. */
static bool air72_light_park(int *saved) {
    struct air72_lid_status lid;
    if(!smc_air72_lid_status(&lid) || lid.light_busy)return false;
    int level=smc_air62_slider(-1);
    if(level!=-2 && (level<0 || level>255 || !air_light_set(0)))return false;
    *saved=level;
    return true;
}

static bool air72_light_resume(int saved) {
    if(smc_air62_slider(-1)!=-2)return false;
    if(saved==-2)return true;
    /* The new worker epoch requires a completed off command before
     * any raise, even when the previous epoch ended with LKSB off. */
    return saved>=0 && saved<=255 && smc_air62_light_key(false)==0 &&
        air_light_set(0) && (!saved || air_light_set(saved));
}
#endif

static bool air_lid_fresh(const struct air72_lid_status *lid) {
    return lid->valid && timer_monotonic_us()-lid->sampled_us<=1000000;
}

/* The keyboard is serviced by the kernel while clients are asleep.
 * Consume sleep input here so an emergency wake never reaches a dialog. */
static bool air_escape_pressed(uint64_t start) {
    struct srv_key_event event;
    for(unsigned i=0;i<128 && keyboard_read_event(&event);i++)
        if(event.time_us>=start && event.usage==SRV_KEY_ESCAPE &&
           (event.flags&(SRV_KEY_DOWN_EVENT|SRV_KEY_REPEAT|SRV_KEY_CANCEL))==SRV_KEY_DOWN_EVENT)
            return true;
    return false;
}

struct air_sleep_power {
    uint64_t generation,ac,battery,discharging,sum_mw;
};

/* Count each completed cached generation once. Exclude entry and the
 * first five seconds of gauge settling from the discharge estimate. */
static void air_sleep_sample(struct air_sleep_power *power,uint64_t start) {
    struct battery_service_status b;
    smc_battery_status(&b);
    const struct sbs_snapshot *s=&b.sample;
    if(b.state!=BATTERY_SERVICE_ACTIVE || !(b.flags&BATTERY_CACHE_FRESH) ||
       s->generation<=power->generation || s->started_us<start)return;
    power->generation=s->generation;
    if(b.flags&BATTERY_CACHE_AC_PRESENT) {power->ac++;return;}
    power->battery++;
    if(s->started_us-start<5000000 ||
       (s->valid&(SBS_VALID_VOLTAGE|SBS_VALID_CURRENT))!=(SBS_VALID_VOLTAGE|SBS_VALID_CURRENT) ||
       !s->voltage_uv || s->voltage_uv>20000000 || s->current_ua>=0 || s->current_ua < -20000000)return;
    power->sum_mw+=(s->voltage_uv*(uint64_t)-s->current_ua+500000000)/1000000000;
    power->discharging++;
}

static int air72_desktop_lid_poll(void) {
    struct air72_lid_status lid;
    if(!home_services || !bcm_battery_started || bcm_home_pid<=0 ||
       !gui_server_is_owner((uint64_t)bcm_home_pid))return -1;
    if(!smc_air72_lid_status(&lid)) {
        console_write("air72-lid: sensor unavailable\n");
        return -1;
    }
    if(!air_lid_fresh(&lid)) {
        air_lid_session.armed=air_lid_session.pending=false;
        return 0;
    }
    if(!lid.stable)return 0;
    if(!lid.closed) {
        if(!air_lid_session.armed)
            console_printf("air72-lid: open=1 sample=%u\n",lid.samples);
        air_lid_session.pending=false;
        air_lid_session.armed=true;
        air_lid_session.last_open=lid.sampled_us;
        return 0;
    }
    if(air_lid_session.armed) {
        air_lid_session.armed=false;
        air_lid_session.pending=lid.sampled_us-air_lid_session.last_open<=2000000;
    }
    if(!air_lid_session.pending)return 0;
    struct srv_audio_status audio;
    audio_status(&audio);
    /* If a close overlaps I/O or audio, retry at the next compositor
     * poll while the same fresh closed state persists. */
    if(lid.light_busy || audio.pending || audio.state==SRV_AUDIO_PLAYING ||
       (audio.capabilities&SRV_AUDIO_CAP_PCM_BUSY) || !scheduler_desktop_freeze())return 0;
    air_lid_session.pending=false;

    uint64_t pid=(uint64_t)bcm_home_pid;
    uint64_t sample=lid.samples;
    int level=smc_air62_slider(-1);
    /* LKSB is write-only. Never guess an inherited brightness. */
    bool dark=level<=0 || air_light_set(0);
    bool blank=dark && display_present_blank(pid,true);
    bool opened=false,escape=false;
    struct air_sleep_power power={0};
    struct scheduler_idle_audit idle={0};
    bool auditing=blank && scheduler_idle_audit_start();
    uint64_t start=timer_monotonic_us();
    if(blank) {
        console_printf("air72-sleep: cycle=%u closed=1 sample=%u blank=1 keyboard=%d\n",
            ++air_lid_session.cycles,sample,(int64_t)level);
        while(air_lid_wait()) {
            if(!smc_air72_lid_status(&lid) || !air_lid_fresh(&lid))break;
            if(lid.samples>sample && lid.stable && !lid.closed) {opened=true;break;}
            if(air_escape_pressed(start)) {escape=true;break;}
            if(lid.samples!=sample) {
                sample=lid.samples;
                air_sleep_sample(&power,start);
            }
        }
    }
    uint64_t elapsed=timer_monotonic_us()-start;
    if(auditing)scheduler_idle_audit_stop(&idle);
    /* Always attempt both restores, even after uncertain entry. */
    bool lit=display_present_blank(pid,false);
    for(unsigned i=0;!lit && i<3 && air_lid_wait();i++)lit=display_present_blank(pid,false);
    bool keys=level<=0 || air_light_set(level);
    keyboard_set_event_mode(false);
    keyboard_set_event_mode(true);
    mouse_discard_pending();
    scheduler_desktop_thaw();
    console_printf("air72-wake: cycle=%u opened=%u sample=%u elapsed_us=%u lit=%u keys=%u hlt=%u returns=%u\n",
        air_lid_session.cycles,(uint64_t)opened,lid.samples,elapsed,(uint64_t)lit,(uint64_t)keys,
        idle.enters,idle.returns);
    console_printf("air72-standby: cycle=%u escape=%u ac=%u battery=%u discharging=%u mean_mw=%u\n",
        air_lid_session.cycles,(uint64_t)escape,power.ac,power.battery,power.discharging,
        power.discharging?power.sum_mw/power.discharging:0);
    return opened && lit && keys?1:2;
}
