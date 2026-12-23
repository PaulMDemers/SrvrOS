/* Drive the actual connected-idle transaction with deterministic service ticks. */
#include <assert.h>
#include <stdio.h>
#include <srvros/smc.h>
#include <srvros/battery_service.h>
#include <srvros/keyboard.h>
#include <srvros/audio_abi.h>
#include <srvros/scheduler.h>
#include <srvros/idle_audit.h>

static bool home_services,bcm_battery_started=true;
static int64_t bcm_home_pid=7;
static uint64_t now=500000,entered;
static struct air72_lid_status status={.samples=2,.stable=true,.valid=true};
static bool busy,frozen,blank,sensor=true,refuse,stuck,stale;
static int light=16,restored,discards,scans;
static uint64_t open_after=2000000;
static struct battery_service_status pack;
static struct srv_key_event key;
void smc_battery_status(struct battery_service_status *out) {*out=pack;}
bool keyboard_read_event(struct srv_key_event *out) {
    if(!key.usage)return false;
    *out=key;key.usage=0;return true;
}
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
    assert(now-entered<100000000);
    if(blank && !stuck && now-entered>open_after)status.closed=false;
    if(blank && stuck && now-entered>60000000)
        key=(struct srv_key_event){.usage=SRV_KEY_ESCAPE,.flags=SRV_KEY_DOWN_EVENT,.time_us=now};
    return true;
}
static bool display_present_blank(uint64_t pid,bool dark) {
    assert(pid==7 && frozen && light<=0);
    if(dark && refuse)return false;
    if(!dark && blank)restored++;
    blank=dark;
    return true;
}
void keyboard_set_event_mode(bool enabled) {if(enabled)scans++;}
static void mouse_discard_pending(void) {discards++;}
static bool off_refused;
int smc_air62_light_key(bool raise) {
    assert(!raise && frozen && light==-2 && !status.light_busy);
    return off_refused?-1:smc_air62_slider(0);
}
#define SRVROS_AIR72_S3_HOME
#include "../kernel/src/air72_lid.inc"

static void exercise_s3_light(void) {
    const int levels[]={-2,0,1,16,101,255};
    assert(scheduler_desktop_freeze());
    for (unsigned i=0;i<sizeof levels/sizeof *levels;i++) {
        int saved=-1;
        light=levels[i];
        status.light_busy=true;
        assert(!air72_light_park(&saved) && saved==-1);
        status.light_busy=false;
        assert(air72_light_park(&saved) && saved==levels[i] && !status.light_busy);
        assert(light==(saved==-2?-2:0));
        if(saved!=-2)assert(!air72_light_resume(saved));
        light=-2;
        assert(air72_light_resume(saved) && light==saved && !status.light_busy);
    }
    int saved;
    light=-1;assert(!air72_light_park(&saved));
    light=-2;off_refused=true;
    assert(!air72_light_resume(16) && light==-2);
    off_refused=false;light=16;
    scheduler_desktop_thaw();
    puts("air72: PASS S3 keyboard light continuity, busy, unknown and off refusal");
}

static int cycle(void) {
    status.closed=false;
    assert(!air72_desktop_lid_poll());
    status.closed=true;status.samples+=2;now+=200000;
    int result=air72_desktop_lid_poll();
    assert(!frozen && !blank && !status.light_busy);
    return result;
}
int main(void) {
    exercise_s3_light();
    assert(air72_desktop_lid_poll()==-1);
    home_services=true;status.closed=true;
    assert(!air72_desktop_lid_poll()); /* booted closed */
    busy=true;assert(!cycle() && !restored);
    now+=5000000;
    busy=false;assert(air72_desktop_lid_poll()==1 && restored==1);
    restored=scans=discards=0;
    refuse=true;assert(cycle()==2 && light==16);
    refuse=false;
    assert(cycle()==1 && cycle()==1 && light==16 && restored==2);
    stuck=true;assert(cycle()==2 && now-entered>=60000000 && light==16);
    assert(!air72_desktop_lid_poll() && restored==3);
    entered=now;stale=true;assert(cycle()==2 && now-entered<1500000 && restored==4);
    stale=stuck=false;
    light=-2;assert(cycle()==1 && light==-2 && restored==5);
    open_after=75000000;
    assert(cycle()==1 && now-entered>=open_after && restored==6);
    key=(struct srv_key_event){.usage=SRV_KEY_ESCAPE,.flags=SRV_KEY_DOWN_EVENT,.time_us=now-1};
    assert(!air_escape_pressed(now));
    key=(struct srv_key_event){.usage=SRV_KEY_ESCAPE,.flags=SRV_KEY_DOWN_EVENT|SRV_KEY_REPEAT,.time_us=now};
    assert(!air_escape_pressed(now));
    sensor=false;assert(air72_desktop_lid_poll()==-1);
    assert(scans==7 && discards==7);
    struct air_sleep_power power={0};
    pack=(struct battery_service_status){.state=BATTERY_SERVICE_ACTIVE,.flags=BATTERY_CACHE_FRESH,
        .sample={.started_us=now,.generation=1,.voltage_uv=8000000,.current_ua=-500000,
                 .valid=SBS_VALID_VOLTAGE|SBS_VALID_CURRENT}};
    air_sleep_sample(&power,now-1000000);
    assert(power.battery==1 && !power.discharging);
    pack.sample.generation++;
    air_sleep_sample(&power,now-6000000);
    air_sleep_sample(&power,now-6000000);
    assert(power.sum_mw==4000 && power.battery==2 && power.discharging==1);
    pack.sample.generation++;pack.flags|=BATTERY_CACHE_AC_PRESENT;
    air_sleep_sample(&power,now-6000000);
    assert(power.ac==1 && power.sum_mw==4000 && power.battery==2);
    pack.sample.generation++;pack.flags=BATTERY_CACHE_STALE;
    air_sleep_sample(&power,now-6000000);
    assert(power.ac==1 && power.discharging==1);
    puts("air72-lid: PASS repeated wake, retry, refused, stale, Escape, long sleep, discharge and unknown keyboard baseline");
}
