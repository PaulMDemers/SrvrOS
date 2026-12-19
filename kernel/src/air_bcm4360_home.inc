/* The dedicated image owns the boot log. Start user address spaces only
 * after the diagnostic has checked the sole root and mapped both BARs.
 * No bus mastering or STA callback may overlap desktop startup/teardown. */
static int64_t bcm_home_pid;
static bool bcm_interactive,bcm_ordinary,bcm_power;
#include "air72_connected_power.inc"
#include "air72_discharge.inc"

bool air_bcm4360_interactive(void) { return bcm_interactive; }
static bool bcm_home_opened,bcm_home_ready,bcm_home_safe=true;
static bool bcm_battery_started;

/* The controller brackets the only desktop session in this image. A
 * refused optional sensor must still allow offline or connected Home. */
static bool bcm_battery_finish(void) {
    bool stopped=!bcm_battery_started || smc_quiesce();
    struct smc_power_trace trace;
    struct battery_service_status state;
    smc_power_trace_read(&trace);
    battery_service_status(&state);
    console_printf("air72-battery: started=%u stopped=%u ac=%u battery=%u phase=%u attempts=%u rejected=%u error=%u fault=%u\n",
        (uint64_t)bcm_battery_started,(uint64_t)stopped,(uint64_t)trace.ac_samples,
        (uint64_t)trace.battery_samples,(uint64_t)trace.phase,state.attempts,state.rejected,
        (uint64_t)state.error,(uint64_t)trace.fault_code);
    return stopped;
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
        bcm_home_opened=home_open();
        console_printf("air-bcm4360: home_display=%u console_sync=%u\n",
            (uint64_t)home_attached,(uint64_t)synced);
        if(bcm_home_opened && home_attached) {
            if(bcm_discharge)discharge.started=smc_air72_battery_init();
            else if(bcm_ordinary && !bcm_power)bcm_battery_started=smc_air72_battery_init();
            const char *dir=workspace_log_directory();
            char args[128]="--home-wifi-check ";
            unsigned used=sizeof("--home-wifi-check ")-1;
            if(bcm_ordinary)
                bcm_home_pid=process_spawn_background_elf_args_quiet("/fat/bin/deskd",
                    bcm_discharge?"--home-apps --wifi-discharge":
                    bcm_power?"--home-apps --wifi-power":"--home-apps --wifi-ready");
            else if(bcm_interactive)
                bcm_home_pid=process_spawn_background_elf_args_quiet("/fat/bin/deskd","--home-wifi --internal");
            else if(dir && *dir) {
                while(*dir && used<sizeof args-1)args[used++]=*dir++;
                args[used]=0;
                if(!*dir)bcm_home_pid=process_spawn_background_elf_args_quiet("/fat/bin/deskd",args);
            }
            bcm_home_ready=bcm_home_pid>0 && process_wait_startup(bcm_home_pid,1000);
        }
    }
    return bcm_home_ready && !process_exit_status(bcm_home_pid,NULL);
}

static bool bcm_home_due(void *arg) {
    return timer_ticks()>=*(const uint64_t *)arg;
}

static bool bcm_desktop_wait(unsigned ticks) {
    static struct scheduler_wait_queue wait;
    uint64_t tick=timer_ticks()+ticks;
    if(!scheduler_wait_timeout(&wait,bcm_home_due,&tick,tick))scheduler_yield();
    return bcm_home_pid>0 && !process_exit_status(bcm_home_pid,NULL);
}

static bool bcm_desktop_turn(void) { return bcm_desktop_wait(1); }

static bool bcm_desktop_stop(void) {
    uint64_t deadline=timer_monotonic_us()+40000000,status=UINT64_MAX;
    while(bcm_home_pid>0 && !process_exit_status(bcm_home_pid,NULL) &&
          ((bcm_interactive && bcm_home_ready) || timer_monotonic_us()<deadline))bcm_desktop_turn();
    bool exited=bcm_home_pid>0 && process_exit_status(bcm_home_pid,NULL) &&
        process_wait(bcm_home_pid,&status,false)==bcm_home_pid;
    bcm_home_safe=(bcm_home_pid<=0 || exited) && (!bcm_home_opened || home_close());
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
    if(bcm_discharge)discharge_observe();
    if(bcm_power)connected_observe(epoch,polls,packets,beacons);
    return bcm_desktop_wait(air_bcm4360_adaptive()?5:1);
}

/* A failed scheduling turn or a crashed desktop is not a clean exit. */
bool air_bcm4360_home_exited(void) {
    uint64_t status=UINT64_MAX;
    return bcm_is_owner() && bcm_state()==BCM_RUNNING && bcm_home_pid>0 &&
        process_exit_status(bcm_home_pid,&status) && !status;
}
