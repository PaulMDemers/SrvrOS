#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <srvros/audio_abi.h>

#define SRVROS_PRO112_WIFI
static bool unified112=true, pwm112_bound=true;
static uint64_t home112_hold=1,now=1000000,root=2,ticks,halted;
static bool parked,keys,panel,requested,radio_ready,audio,busy;
static unsigned starts;
static int sensor;
static struct { int token; bool active,vm,fault; uint64_t pid,frames; } broker112={1,true,false,false,2,10};
static bool display_present_owned_staging(uint64_t pid) { return pid==2; }
static void *process_current(void) { return &root; }
static uint64_t process_pid(void *p) { assert(p==&root);return 2; }
static int smc_pro112_lid(void) { assert(!parked);return sensor; }
static int smc_pro112_lid_parked(void) { assert(parked && panel);return sensor; }
static bool scheduler_io_active(void) { return busy; }
static bool workspace_mount_hold_valid(uint64_t token) { return token==1; }
static bool xhci_pro112_trial_input_ready(void) { return true; }
static bool timer_idle_wakeup_ready(void) { return true; }
static void audio_status(struct srv_audio_status *s) {
    *s=(struct srv_audio_status){.state=audio?SRV_AUDIO_PLAYING:SRV_AUDIO_READY};
}
static void audio_request(unsigned op,unsigned value) {
    assert(audio && op==SRV_AUDIO_STOP && !value);audio=false;
}
static void pro112_cpu_dim(bool dim) { assert(!dim && !parked); }
static bool pro112_wifi_sleep(bool close) { requested=close;return radio_ready; }
static bool scheduler_s3_park(void) {
    assert(!parked && !busy && !audio && requested && radio_ready); parked=true; return true;
}
static void scheduler_s3_unpark(void) { assert(parked && root==2 && !keys && !panel);parked=false; }
static uint64_t vmm_current_address_space(void) { return root; }
static uint64_t vmm_kernel_address_space(void) { return 1; }
static void vmm_switch_address_space(uint64_t value) { assert(parked);root=value; }
static bool live112_sleep_begin(void) { assert(parked && root==1);starts++;return true; }
static bool live112_sleep_end(void) { assert(parked && root==1 && !panel);return true; }
static bool smc_pro112_keyboard_sleep(bool dark) { assert(parked && keys!=dark);keys=dark;return true; }
static bool backlight_pro112_sleep(int *token,bool dark) {
    assert(token==&broker112.token && panel!=dark && keys);panel=dark;return true;
}
static uint64_t timer_monotonic_us(void) { return now; }
static uint64_t timer_ticks(void) { return ticks; }
static void sleep112_halt(void) {
    assert(parked && panel && keys && root==1 && requested);
    ticks++; now+=10000;
    assert(++halted<=9000);
    if(halted==9000)sensor=starts==3?-1:0;
}
static void console_write(const char *s) { (void)s; }
static void console_printf(const char *s,...) { (void)s; }
#include "../kernel/diagnostics/pro112_sleep.inc"

static int poll_lid(int value) { sensor=value;now+=250000;return sleep112_poll(); }
int main(void) {
    broker112.vm=true;
    assert(poll_lid(1)==-1);
    broker112.vm=false;
    assert(!poll_lid(1) && !poll_lid(1) && !requested); /* Never saw open. */
    assert(!poll_lid(0) && !poll_lid(1) && !poll_lid(0) && !starts);
    assert(!poll_lid(1) && !poll_lid(1) && requested);
    assert(!poll_lid(0) && !requested); /* Reopened during disconnect. */
    for(unsigned n=1;n<=3;n++) {
        assert(!poll_lid(-2) && !poll_lid(1));
        busy=true;assert(!poll_lid(1) && !requested);busy=false;
        audio=true;assert(!poll_lid(1) && !requested && !audio);
        radio_ready=false;assert(!poll_lid(1) && requested && !parked);
        radio_ready=true;halted=0;
        assert(poll_lid(1)==(n==3?-1:1));
        assert(starts==n && !requested && !parked && root==2 && !keys && !panel);
        assert(sleep112.last_us==90000000 && sleep112.last_halts==9000);
        broker112.frames+=20;
    }
    assert(sleep112.cycles==2 && sleep112.failed && poll_lid(0)==-1 && starts==3);
    sleep112_report();
    puts("PASS Pro11,2 two 90 s suspend-to-idle cycles, early reopen, busy services, sensor failure recovery");
}
