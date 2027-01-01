/* The dedicated image owns the boot log. Start user address spaces only
 * after the diagnostic has checked the sole root and mapped both BARs.
 * No bus mastering or STA callback may overlap desktop startup/teardown. */
#ifdef SRVROS_AIR71_CONNECTED
static bool connected_done,connected_clean;
extern bool battery_home_display_session_run(void *,struct limine_memmap_response *);
#else
static int64_t bcm_home_pid;
#endif
static bool bcm_interactive,bcm_ordinary,bcm_power;
#include "air72_connected_power.inc"
#include "air72_discharge.inc"

bool air_bcm4360_interactive(void) { return bcm_interactive; }
static bool bcm_home_framebuffer,bcm_home_opened,bcm_home_ready,bcm_home_safe=true;
static bool home_services;
#ifndef SRVROS_AIR71_WIFI_HOME
static bool bcm_battery_started,home_hotplug;
static bool home_media_ok=true,home_audio_ok=true,home_battery_ok=true,home_display_ok=true;
#endif
#ifdef SRVROS_AIR72_S3_HOME
static bool home_sleep_requested;
static void air72_home_suspend(void);
#endif

/* The early radio path bypasses the general monitor's service startup.
 * Keep optional devices independent and leave all timed profiles alone.
 * The workspace and controller already belong to the boot session. */
static void home_services_start(void) {
#ifdef SRVROS_AIR71_WIFI_HOME
    if(!bcm_ordinary || bcm_power || !display_profile_is_air71_board())return;
    home_services=true;
    thermal_init();
    smc_air71_keys_init(true);
    audio_init_air71();
#else
    if(!bcm_ordinary || bcm_power || !display_profile_is_air72_board())return;
    /* deskd reads the light profile once at startup. Install it before
     * spawning Home and retain the profile and its counters across S3. */
    home_services=true;
    thermal_init();
    bool smc_ready=true;
#ifdef SRVROS_AIR72_S3_HOME
    if(home_sleep_requested)smc_ready=smc_air72_signal_release();
#endif
    bcm_battery_started=smc_ready && smc_air72_home_init(true);
    gui_light_air72();
    audio_init_air72();
    /* The S3 image reconstructed just the direct drive and top case.
     * Keep the deferred reader and hub out of normal enumeration. */
#ifdef SRVROS_AIR72_S3_HOME
    if(!home_sleep_requested)
#endif
        home_hotplug=xhci_hotplug_start();
    console_printf("air72-home: services=1 hotplug=%u smc=%u\n",
        (uint64_t)home_hotplug,(uint64_t)bcm_battery_started);
#endif
}

static bool home_services_finish(void) {
    if(!home_services)return true;
#ifdef SRVROS_AIR71_WIFI_HOME
    /* home_close owns the keyboard and the panel. */
    bool quiet=audio_home_finish();
    console_printf("air71-home: audio_quiet=%u\n",(uint64_t)quiet);
    return quiet;
#else
    struct gui_light_stats keys=gui_light_stop();
    bool audio_ok=audio_home_finish();
    bool media_ok=!home_hotplug || xhci_hotplug_finish();
    home_media_ok=media_ok;
    home_audio_ok=audio_ok;
    struct srv_audio_status audio;
    audio_status(&audio);
    struct srv_thermal_status thermal;
    thermal_status(&thermal);
    struct srv_smc_status fan;
    smc_status(&fan);
    console_printf("air72-home-shutdown: media_closed=%u audio_quiet=%u state=%u codec=%x subsystem=%x caps=%u tests=%u completed=%u error=%u\n",
        (uint64_t)media_ok,(uint64_t)audio_ok,(uint64_t)audio.state,(uint64_t)audio.codec_vendor,
        (uint64_t)audio.codec_subsystem,(uint64_t)audio.capabilities,audio.tests_started,audio.tests_completed,
        (uint64_t)audio.error);
    console_printf("air72-home-sensors: cpu=%u cpu_samples=%u fan=%u fan_samples=%u count=%u dim=%u raise=%u kbd_dim=%u kbd_raise=%u\n",
        (uint64_t)thermal.state,(uint64_t)thermal.samples,(uint64_t)fan.state,(uint64_t)fan.samples,
        (uint64_t)fan.fan_count,(uint64_t)keys.dim,(uint64_t)keys.raise,(uint64_t)keys.kbd_dim,(uint64_t)keys.kbd_raise);
    return media_ok && audio_ok;
#endif
}

/* The controller brackets the only desktop session in this image. A
 * refused optional sensor must still allow offline or connected Home. */
static bool bcm_battery_finish(void) {
#ifdef SRVROS_AIR71_WIFI_HOME
    return !home_services || smc_quiesce();
#else
    bool stopped=!bcm_battery_started || smc_quiesce();
    home_battery_ok=stopped;
    struct smc_power_trace trace;
    struct battery_service_status state;
    smc_power_trace_read(&trace);
    if(home_services)console_printf("air72-home-light: keyboard=%u attributes=%u baseline=%u up=%u down=%u slider=%u peak=%u level=%u auto_off=%u errors=%u\n",
        (uint64_t)trace.keyboard_match,(uint64_t)trace.keyboard_attributes,(uint64_t)trace.light_baseline,
        (uint64_t)trace.light_up,(uint64_t)trace.light_down,(uint64_t)trace.light_slider,(uint64_t)trace.light_peak,
        (uint64_t)trace.light_level,(uint64_t)trace.light_auto_off,(uint64_t)trace.light_errors);
    battery_service_status(&state);
    console_printf("air72-battery: started=%u stopped=%u ac=%u battery=%u phase=%u attempts=%u rejected=%u error=%u fault=%u\n",
        (uint64_t)bcm_battery_started,(uint64_t)stopped,(uint64_t)trace.ac_samples,
        (uint64_t)trace.battery_samples,(uint64_t)trace.phase,state.attempts,state.rejected,
        (uint64_t)state.error,(uint64_t)trace.fault_code);
    return stopped;
#endif
}

static bool bcm_desktop_start(void) {
    bcm_home_safe=false;
    if(bcm_ordinary)console_write("Starting Home. Choose a network in Settings.\n");
    else if(bcm_interactive)console_write("Opening Home. Use Settings to connect. Exit Home to return to Ubuntu.\n");
    else console_write("BCM4360  Opening Home and Settings. Wi-Fi check runs automatically.\n");
    console_sync();
    if(boot_system_init_mode(home_options,true,true)) {
        /* Init emits console output after the first sync. Drain those
         * updates before handing exclusive access to the display driver. */
        bool synced=console_sync();
        /* This dedicated Air6,1 trial uses the inherited framebuffer.
         * The Air7,2 display backend is specific to Broadwell. */
        bool framebuffer=display_profile_is_air61_wifi_board() && !bcm_ordinary;
        bcm_home_opened=framebuffer ?
            synced && !home_attached && display_access_allowed() && display_present_handoff_idle() :
            home_open();
        console_printf("air-bcm4360: home_display=%u console_sync=%u\n",
            (uint64_t)home_attached,(uint64_t)synced);
        bcm_home_framebuffer=framebuffer && bcm_home_opened;
        if(framebuffer)console_printf("air-bcm4360: boot_framebuffer=%u\n",(uint64_t)bcm_home_opened);
        if(bcm_home_opened && (home_attached || framebuffer)) {
            if(bcm_discharge)discharge.started=smc_air72_battery_init();
            else home_services_start();
#ifdef SRVROS_AIR71_CONNECTED
            return home_attached && home_services && workspace_log_active();
#else
            const char *dir=workspace_log_directory();
            if(bcm_ordinary)
                bcm_home_pid=process_spawn_background_elf_args_quiet("/fat/bin/deskd",
#ifdef SRVROS_AIR71_RECONNECT
                    "--home-apps --wifi-reconnect");
#else
#ifdef SRVROS_AIR72_S3_HOME
                    home_sleep_requested?"--home-apps --air72-sleep-check":
#endif
                    bcm_discharge?"--home-apps --wifi-discharge":
                    bcm_power?"--home-apps --wifi-power":"--home-apps --wifi-ready");
#endif
            else if(bcm_interactive)
                bcm_home_pid=process_spawn_background_elf_args_quiet("/fat/bin/deskd","--home-wifi --internal");
            else if(dir && *dir) {
                const char *prefix=framebuffer?"--home-wifi-fb-check ":"--home-wifi-check ";
                char args[128];
                unsigned used=0;
                while(prefix[used]) { args[used]=prefix[used];++used; }
                while(*dir && used<sizeof args-1)args[used++]=*dir++;
                args[used]=0;
                if(!*dir)bcm_home_pid=process_spawn_background_elf_args_quiet("/fat/bin/deskd",args);
            }
            bcm_home_ready=bcm_home_pid>0 && process_wait_startup(bcm_home_pid,1000);
#endif
        }
    }
#ifdef SRVROS_AIR71_CONNECTED
    return false;
#else
    return bcm_home_ready && !process_exit_status(bcm_home_pid,NULL);
#endif
}

static bool bcm_home_due(void *arg) {
    return timer_ticks()>=*(const uint64_t *)arg;
}

#ifndef SRVROS_AIR71_WIFI_HOME
#include "air72_lid.inc"
#endif

static bool bcm_desktop_wait(unsigned ticks) {
    static struct scheduler_wait_queue wait;
    uint64_t tick=timer_ticks()+ticks;
    if(!scheduler_wait_timeout(&wait,bcm_home_due,&tick,tick))scheduler_yield();
#ifdef SRVROS_AIR71_CONNECTED
    return !__atomic_load_n(&connected_done,__ATOMIC_ACQUIRE);
#else
    return bcm_home_pid>0 && !process_exit_status(bcm_home_pid,NULL);
#endif
}

static bool bcm_desktop_turn(void) { return bcm_desktop_wait(1); }

static bool bcm_desktop_stop(void) {
#ifdef SRVROS_AIR71_CONNECTED
    /* The battery supervisor reaps the entire process lifetime. */
    bool exited=__atomic_load_n(&connected_done,__ATOMIC_ACQUIRE) && connected_clean;
    bool clients_closed=!bcm_home_ready || exited;
    uint64_t status=exited?0:UINT64_MAX;
#else
    uint64_t deadline=timer_monotonic_us()+40000000,status=UINT64_MAX;
    while(bcm_home_pid>0 && !process_exit_status(bcm_home_pid,NULL) &&
          ((bcm_interactive && bcm_home_ready) || timer_monotonic_us()<deadline))bcm_desktop_turn();
    bool exited=bcm_home_pid>0 && process_exit_status(bcm_home_pid,NULL) &&
        process_wait(bcm_home_pid,&status,false)==bcm_home_pid;
    bool clients_closed=bcm_home_pid<=0 || exited;
#endif
    bool services_closed=clients_closed && home_services_finish();
    bool display_closed=clients_closed;
    if(display_closed && bcm_home_framebuffer) {
        display_closed=!home_attached && display_access_allowed() && display_present_handoff_idle();
        console_printf("air-bcm4360: boot_framebuffer_closed=%u\n",(uint64_t)display_closed);
        xhci_print_input_summary();
    } else if(display_closed && bcm_home_opened)display_closed=home_close();
#ifndef SRVROS_AIR71_WIFI_HOME
    home_display_ok=display_closed;
#endif
    bcm_home_safe=services_closed && display_closed;
    if(bcm_home_safe)console_set_framebuffer_muted(false);
    console_printf("air-bcm4360: desktop_ready=%u exited=%u status=%u display_closed=%u\n",
        (uint64_t)bcm_home_ready,(uint64_t)exited,status,(uint64_t)bcm_home_safe);
    return bcm_home_safe && bcm_home_ready && exited && !status;
}

#include "air_bcm4360_owner.inc"

bool air_bcm4360_home_turn(void) {
    return bcm_is_owner() && bcm_state()==BCM_RUNNING && bcm_desktop_turn();
}

bool air_bcm4360_adaptive(void) {
    return bcm_power && __atomic_load_n(&comparison.adaptive,__ATOMIC_ACQUIRE);
}

bool air_bcm4360_connected_turn(uint64_t epoch,uint64_t polls,uint64_t packets,uint64_t beacons) {
    if(!bcm_is_owner() || bcm_state()!=BCM_RUNNING)return false;
#ifdef SRVROS_AIR72_S3_HOME
    air72_notify_link();
#endif
    if(bcm_discharge)discharge_observe();
    if(bcm_power)connected_observe(epoch,polls,packets,beacons);
    return bcm_desktop_wait(air_bcm4360_adaptive()?5:1);
}

/* A failed scheduling turn or a crashed desktop is not a clean exit. */
bool air_bcm4360_home_exited(void) {
#ifdef SRVROS_AIR71_CONNECTED
    return bcm_is_owner() && bcm_state()==BCM_RUNNING &&
        __atomic_load_n(&connected_done,__ATOMIC_ACQUIRE) && connected_clean;
#else
    uint64_t status=UINT64_MAX;
    return bcm_is_owner() && bcm_state()==BCM_RUNNING && bcm_home_pid>0 &&
        process_exit_status(bcm_home_pid,&status) && !status;
#endif
}
