/* Exercise the Air6,1 foreground/controller handoff without hardware. */
#include <assert.h>
#include <pthread.h>
#include <sched.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../kernel/diagnostics/bcm4360_sta.h"
#define SRVROS_BCM4360_MODEL
#define SRVROS_AIR61_WIFI
struct scheduler_wait_queue { int unused; };
static pthread_t radio;
static _Thread_local bool owner,masked;
static atomic_bool polling;
static bool air61_laptop_services=true,clean=true,skip,busy,failed_spawn;
static unsigned runs;
static bool settings;
static void arch_enable_interrupts(void) { masked=false; }
static void air61_wifi_mask(void) { masked=true; }
static void halt_forever(void) { abort(); }
static void console_printf(const char *fmt,...) {(void)fmt;}
static int xhci_keyboard_count(void) {return 1;}
static bool workspace_log_active(void) {return true;}
static bool net_device_registry_empty(void) {return !busy;}
static void bcm_forget(void *p,size_t n) {memset(p,0,n);}
static bool bcm_local_prompt(uint8_t *p,uint8_t *n,bool handshake,bool interactive) {
    assert(!settings && !masked && !handshake && interactive);
    *p=1;*n=2;return !skip;
}
static bool wpa2_nonce_generate(uint8_t *n) {*n=3;return true;}
static uint64_t timer_ticks(void) {return 1;}
static uint64_t scheduler_current_thread_id(void) {return owner?2:1;}
static void scheduler_yield(void) {sched_yield();}
static void scheduler_wake_all(struct scheduler_wait_queue *q) {(void)q;}
static bool scheduler_wait(struct scheduler_wait_queue *q,bool (*due)(void *),void *arg) {
    (void)q;sched_yield();return due(arg);
}
static bool scheduler_wait_timeout(struct scheduler_wait_queue *q,bool (*due)(void *),void *arg,uint64_t tick) {
    assert(tick==2 && owner);atomic_store(&polling,true);return scheduler_wait(q,due,arg);
}
static void (*entry)(void *);
static void *run(void *arg) {owner=true;entry(arg);return NULL;}
static bool scheduler_spawn(const char *name,void (*fn)(void *),void *arg) {
    assert(!strcmp(name,"bcm4360") && !owner && !masked);
    entry=fn;return !failed_spawn && !pthread_create(&radio,NULL,run,arg);
}
static bool air61_run_desktop(const char *args) {
    assert(masked && !owner && args);
    while(!atomic_load(&polling))sched_yield();
    runs++;return clean;
}
#include "../kernel/src/air61_wifi.inc"
bool air_bcm4360_probe(enum air_bcm_scope scope) {
    assert(masked && scope==(settings?AIR_BCM_PROFILES:AIR_BCM_HOME) && !busy);return true;
}
bool air_bcm4360_retired(void) {return true;}
void air_bcm4360_result(void) {assert(masked && !owner);}
static void exercise_session(void) {
    assert(air_bcm4360_home_start());
    assert(!air_bcm4360_adaptive());
    while(air_bcm4360_connected_turn(1,2,3,4)) {}
    assert(air_bcm4360_home_exited()==clean);
    assert(air_bcm4360_home_stop()==clean);
}
void air_bcm4360_personal(bool automatic) {
    assert(owner && settings && !automatic);
    exercise_session();
}
void air_bcm4360_prove(uint8_t p[32],uint8_t n[32],bool dhcp,uint8_t next[32],bool client) {
    assert(!settings && owner && dhcp && client && *p==1 && *n==2 && *next==3);
    exercise_session();
}
int main(void) {
    assert(!air_bcm4360_connected_turn(1,2,3,4));
    busy=true;air61_wifi_prepare(true);assert(!air61_radio.armed);busy=false;
    skip=true;air61_wifi_prepare(false);assert(!air61_radio.armed && !air61_radio.pmk[0]);skip=false;
    for(int mode=0;mode<2;mode++)for(int i=0;i<3;i++) {
        settings=mode;
        memset(&bcm_job,0,sizeof bcm_job);
        memset(&air61_radio,0,sizeof air61_radio);
        atomic_store(&polling,false);
        failed_spawn=i==2;clean=i==0;runs=0;
        air61_wifi_prepare(settings);assert(air61_radio.armed && air61_radio.settings==settings);
        assert(air61_wifi_session()==clean);
        if(!failed_spawn)assert(!pthread_join(radio,NULL));
        assert(runs==!failed_spawn && masked && bcm_state()==BCM_DONE);
        assert(!air61_radio.pmk[0] && !air61_radio.nonce[0] && !air61_radio.next[0]);
    }
    puts("PASS Air6,1 Wi-Fi session, failed desktop, controller refusal and cancellation");
}
