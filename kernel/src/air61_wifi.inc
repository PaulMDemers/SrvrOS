/* The Haswell session owns deskd, the battery supervisor and presentation.
 * The radio maps its BARs before init can create any user address spaces.
 * Its controller must return before the Haswell display lease is released. */
static struct {
    uint8_t pmk[32],nonce[32],next[32];
    bool armed,done,clean,settings;
} air61_radio;

#ifndef SRVROS_BCM4360_MODEL
static void air61_wifi_mask(void) { __asm__ volatile("cli" ::: "memory"); }
#endif

static void air61_wifi_prepare(bool settings) {
    if(!xhci_keyboard_count() || !workspace_log_active() || !net_device_registry_empty())return;
    air61_wifi_mask();
    bool clean=air_bcm4360_probe(settings?AIR_BCM_PROFILES:AIR_BCM_HOME);
    arch_enable_interrupts();
    if(!air_bcm4360_retired())halt_forever();
    if(clean && settings) {
        air61_radio.settings=true;
        air61_radio.armed=true;
    } else if(clean && bcm_local_prompt(air61_radio.pmk,air61_radio.nonce,false,true) &&
       wpa2_nonce_generate(air61_radio.next))air61_radio.armed=true;
    if(!air61_radio.armed)bcm_forget(&air61_radio,sizeof air61_radio);
    console_printf("air61-wifi: attached=%u armed=%u\n",(uint64_t)clean,(uint64_t)air61_radio.armed);
}

bool air_bcm4360_interactive(void) { return true; }

static bool bcm_desktop_start(void) {
    return air61_radio.armed && air61_laptop_services && workspace_log_active();
}

static void air61_wifi_foreground(void) {
    air61_wifi_mask();
    air61_radio.clean=air61_run_desktop("--air61-sustained");
    __atomic_store_n(&air61_radio.done,true,__ATOMIC_RELEASE);
    arch_enable_interrupts();
}

static bool bcm_desktop_stop(void) {
    return __atomic_load_n(&air61_radio.done,__ATOMIC_ACQUIRE) && air61_radio.clean;
}

#include "air_bcm4360_owner.inc"

static bool air61_wifi_due(void *arg) {
    return __atomic_load_n(&air61_radio.done,__ATOMIC_ACQUIRE) || timer_ticks()>=*(uint64_t *)arg;
}

bool air_bcm4360_home_turn(void) {
    static struct scheduler_wait_queue wait;
    if(!bcm_is_owner() || bcm_state()!=BCM_RUNNING)return false;
    uint64_t tick=timer_ticks()+1;
    if(!scheduler_wait_timeout(&wait,air61_wifi_due,&tick,tick))scheduler_yield();
    return !__atomic_load_n(&air61_radio.done,__ATOMIC_ACQUIRE);
}

/* The Air7,2 connected power comparison owns its adaptive radio policy.
 * Keep the Air6,1 lease on the same one-tick wait as discovery. */
bool air_bcm4360_adaptive(void) { return false; }

bool air_bcm4360_connected_turn(uint64_t epoch,uint64_t polls,uint64_t packets,uint64_t beacons) {
    (void)epoch;(void)polls;(void)packets;(void)beacons;
    return air_bcm4360_home_turn();
}

bool air_bcm4360_home_exited(void) {
    return bcm_is_owner() && bcm_state()==BCM_RUNNING && bcm_desktop_stop();
}

static bool air61_wifi_session(void) {
    arch_enable_interrupts();
    if(air61_radio.settings)bcm_controller_run(NULL,NULL,NULL,true);
    else bcm_controller_run(air61_radio.pmk,air61_radio.nonce,air61_radio.next,true);
    air61_wifi_mask();
    air_bcm4360_result();
    bool retired=air_bcm4360_retired();
    console_printf("air61-wifi: foreground=%u closed=%u retired=%u\n",
        (uint64_t)air61_radio.clean,(uint64_t)bcm_job.closed,(uint64_t)retired);
    return air61_radio.clean && bcm_job.closed && retired && bcm_state()==BCM_DONE;
}
