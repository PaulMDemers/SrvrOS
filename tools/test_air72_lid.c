/* Drive the actual connected-idle transaction with deterministic service ticks. */
#include <assert.h>
#include <stdio.h>
#include <srvros/smc.h>
#include <srvros/audio_abi.h>
#include <srvros/scheduler.h>
#include <srvros/idle_audit.h>

static bool home_lid,bcm_battery_started=true;
static int64_t bcm_home_pid=7;
static uint64_t now=500000,entered;
static struct air72_lid_status status={.samples=2,.stable=true,.valid=true};
static bool busy,frozen,blank,sensor=true,refuse,stuck,stale;
static int light=16,restored,discards,scans;
#define console_write(...) ((void)0)
static void console_printf(const char *fmt,...) {(void)fmt;}
static bool gui_server_is_owner(uint64_t pid) {return pid==7;}
static uint64_t timer_monotonic_us(void) {return now;}
static uint64_t timer_ticks(void) {return now/10000;}
static bool bcm_home_due(void *arg) {return timer_ticks()>=*(uint64_t *)arg;}
static void audio_status(struct srv_audio_status *out) {*out=(struct srv_audio_status){.pending=busy};}
static bool smc_air72_lid_status_mock(struct air72_lid_status *out) {
    *out=status;out->sampled_us=stale?entered:now;return sensor;
}
#define smc_air72_lid_status smc_air72_lid_status_mock
int smc_air62_slider(int level) {
    if(level>=0) {assert(frozen);light=level;status.light_busy=true;}
    return light;
}
bool scheduler_desktop_freeze(void) {assert(!frozen);entered=now;return frozen=true;}
void scheduler_desktop_thaw(void) {assert(frozen);frozen=false;}
bool scheduler_idle_audit_start(void) {assert(frozen && blank);return true;}
void scheduler_idle_audit_stop(struct scheduler_idle_audit *out) {out->enters=out->returns=5;}
bool scheduler_wait_timeout(struct scheduler_wait_queue *q,scheduler_wait_condition_fn ready,void *arg,uint64_t deadline) {
    assert(q && frozen && deadline>timer_ticks() && !ready(arg));
    now=deadline*10000;
    assert(ready(arg));
    status.light_busy=false;
    if(!stale)status.samples++;
    if(blank && !stuck && now-entered>2000000)status.closed=false;
    return true;
}
static bool display_present_blank(uint64_t pid,bool dark) {
    assert(pid==7 && frozen && light<=0);
    if(dark && refuse)return false;
    if(!dark && blank)restored++;
    blank=dark;
    return true;
}
static void keyboard_set_event_mode(bool enabled) {if(enabled)scans++;}
static void mouse_discard_pending(void) {discards++;}
#include "../kernel/src/air72_lid.inc"

static int cycle(void) {
    status.closed=false;
    assert(!air72_desktop_lid_poll());
    status.closed=true;status.samples+=2;now+=200000;
    int result=air72_desktop_lid_poll();
    assert(!frozen && !blank && !status.light_busy);
    return result;
}
int main(void) {
    assert(air72_desktop_lid_poll()==-1);
    home_lid=true;status.closed=true;
    assert(!air72_desktop_lid_poll()); /* booted closed */
    busy=true;assert(cycle()==2 && !restored);
    busy=false;assert(!air72_desktop_lid_poll());
    refuse=true;assert(cycle()==2 && light==16);
    refuse=false;
    assert(cycle()==1 && cycle()==1 && light==16 && restored==2);
    stuck=true;assert(cycle()==2 && now-entered>=30000000 && light==16);
    assert(!air72_desktop_lid_poll() && restored==3);
    entered=now;stale=true;assert(cycle()==2 && now-entered<1500000 && restored==4);
    stale=stuck=false;
    light=-2;assert(cycle()==1 && light==-2 && restored==5);
    sensor=false;assert(air72_desktop_lid_poll()==-1);
    assert(scans==6 && discards==6);
    puts("air72-lid: PASS repeated wake, busy, refused, stale, timeout and unknown keyboard baseline");
}
