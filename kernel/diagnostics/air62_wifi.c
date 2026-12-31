/* Private Haswell Home. The initial desktop owns the display while the
 * controller owns the radio. No second claim from Console or an SSD session. */
#include "../src/air62_wifi.h"
#include "bcm4360_sta.h"
#ifdef SRVROS_PRO112_WIFI
#include "pro112_cpu.h"
#endif
#include <srvros/console.h>
#include <srvros/display_profile.h>
#include <srvros/halt.h>
#include <srvros/net_device.h>
#include <srvros/scheduler.h>
#include <srvros/timer.h>
#include <srvros/workspace.h>
#include <srvros/xhci.h>

static bool (*foreground)(void);
static bool done,clean;

static void bcm_forget(void *p,size_t n) {
    volatile uint8_t *bytes=p;
    while(n--)*bytes++=0;
}
bool air_bcm4360_interactive(void) {return true;}
static bool bcm_desktop_start(void) {return foreground && workspace_active();}
static bool bcm_desktop_stop(void) {
    return __atomic_load_n(&done,__ATOMIC_ACQUIRE) && clean;
}
static void haswell_wifi_foreground(void) {
    clean=foreground();
    __atomic_store_n(&done,true,__ATOMIC_RELEASE);
}
#include "../src/air_bcm4360_owner.inc"

static bool wifi_due(void *arg) {
    return __atomic_load_n(&done,__ATOMIC_ACQUIRE) || timer_ticks()>=*(uint64_t *)arg;
}
bool air_bcm4360_home_turn(void) {
    static struct scheduler_wait_queue wait;
    if(!bcm_is_owner() || bcm_state()!=BCM_RUNNING)return false;
    uint64_t tick=timer_ticks()+1;
    if(!scheduler_wait_timeout(&wait,wifi_due,&tick,tick))scheduler_yield();
    return !__atomic_load_n(&done,__ATOMIC_ACQUIRE);
}
bool air_bcm4360_adaptive(void) {
#ifdef SRVROS_PRO112_WIFI
    /* Only permit the existing quiet receive deadline. The lease and
     * stack still require an idle link, no queued work and no sockets. */
    return pro112_cpu_idle_active();
#else
    return false;
#endif
}
bool air_bcm4360_connected_turn(uint64_t epoch,uint64_t polls,uint64_t packets,uint64_t beacons) {
    (void)epoch;(void)polls;(void)packets;(void)beacons;
    return air_bcm4360_home_turn();
}
bool air_bcm4360_home_exited(void) {
    return bcm_is_owner() && bcm_state()==BCM_RUNNING && bcm_desktop_stop();
}

#ifdef SRVROS_PRO112_WIFI
bool pro112_wifi_sleep(bool closed) {
    /* A failed initial attach can still launch an offline desktop. */
    if (!bcm_job.started) return pro112_wifi_idle();
    return pro112_wifi_waiting(closed);
}
bool pro112_wifi_run(bool (*launch)(void)) {
    if(!launch || foreground || !display_profile_is_pro112_board())return false;
#else
bool air62_wifi_run(bool (*launch)(void)) {
    if(!launch || foreground || !display_profile_is_air62_wifi_board())return false;
#endif
    foreground=launch;
    if(xhci_keyboard_count() && workspace_active() && net_device_registry_empty()) {
        /* Probe while there is still just one address space. The STA
         * watchdog owns interrupt delivery during guarded entry. */
        __asm__ volatile("cli":::"memory");
        bool attached=air_bcm4360_probe(AIR_BCM_PROFILES);
        __asm__ volatile("sti":::"memory");
        if(!air_bcm4360_retired())halt_forever();
        if(attached)bcm_controller_run(NULL,NULL,NULL,true);
    }
#ifdef SRVROS_PRO112_WIFI
    air_bcm4360_result();
    bool idle=pro112_wifi_idle();
#else
    bool idle=air62_wifi_status().retired;
#endif
    if(!idle || (bcm_state()!=BCM_OFF && bcm_state()!=BCM_DONE)) {
        console_write("BCM4360 Wi-Fi retirement failed. Power off manually.\n");
        console_sync();
        halt_forever();
    }
    /* A clean refusal before the controller requested Home still permits
     * an offline desktop. Never repeat a failed desktop launch. */
    if(!bcm_job.started)return launch();
    return bcm_job.closed && bcm_desktop_stop();
}
