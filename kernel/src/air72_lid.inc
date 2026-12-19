/* Air7,2 connected idle, CPU0 only. No firmware transition or PCI power
 * changes. The same session, SMC transport and presentation owner survive. */
#include <srvros/idle_audit.h>
static struct {
    bool armed;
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

static bool air_lid_fresh(const struct air72_lid_status *lid) {
    return lid->valid && timer_monotonic_us()-lid->sampled_us<=1000000;
}

static int air72_desktop_lid_poll(void) {
    struct air72_lid_status lid;
    if(!home_lid || !bcm_battery_started || bcm_home_pid<=0 ||
       !gui_server_is_owner((uint64_t)bcm_home_pid))return -1;
    if(!smc_air72_lid_status(&lid)) {
        console_write("air72-lid: sensor unavailable\n");
        return -1;
    }
    if(!air_lid_fresh(&lid)) { air_lid_session.armed=false;return 0; }
    if(!lid.stable)return 0;
    if(!lid.closed) {
        if(!air_lid_session.armed)
            console_printf("air72-lid: open=1 sample=%u\n",lid.samples);
        air_lid_session.armed=true;
        air_lid_session.last_open=lid.sampled_us;
        return 0;
    }
    if(!air_lid_session.armed)return 0;
    air_lid_session.armed=false;
    struct srv_audio_status audio;
    audio_status(&audio);
    if(lid.sampled_us-air_lid_session.last_open>2000000 || lid.light_busy ||
       audio.pending || audio.state==SRV_AUDIO_PLAYING || (audio.capabilities&SRV_AUDIO_CAP_PCM_BUSY) ||
       !scheduler_desktop_freeze()) {
        console_write("air72-lid: deferred=1\n");
        return 2;
    }

    uint64_t pid=(uint64_t)bcm_home_pid;
    uint64_t sample=lid.samples;
    int level=smc_air62_slider(-1);
    /* LKSB is write-only. Never guess an inherited brightness. */
    bool dark=level<=0 || air_light_set(0);
    bool blank=dark && display_present_blank(pid,true);
    bool opened=false;
    struct scheduler_idle_audit idle={0};
    bool auditing=blank && scheduler_idle_audit_start();
    uint64_t start=timer_monotonic_us();
    if(blank) {
        console_printf("air72-sleep: cycle=%u closed=1 sample=%u blank=1 keyboard=%d\n",
            ++air_lid_session.cycles,sample,(int64_t)level);
        /* Recovery deadline for the attended trial. Re-arm only on a
         * fresh stable open, including after a timeout or SMC failure. */
        while(timer_monotonic_us()-start<30000000 && air_lid_wait()) {
            if(!smc_air72_lid_status(&lid) || !air_lid_fresh(&lid))break;
            if(lid.samples>sample && lid.stable && !lid.closed) {opened=true;break;}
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
    return opened && lit && keys?1:2;
}
