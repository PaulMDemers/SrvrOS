/* Exercise the private lifetime adapter without a radio or firmware. */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

enum { BCM_OPEN_HOME, BCM_RUNNING };
static struct { int radio,caller; bool started; } bcm_job;
static bool connected_done,connected_clean,bcm_home_ready;
static struct response { void *address; } rsdp;
static struct { struct response *response; } rsdp_request,memmap_request;
static int state,notifications,spawns;
static enum { OK, NO_DISPLAY, REFUSED, WRONG_ARGS, NO_PID, TIMEOUT, CRASH, UNCLEAN } trial;
static int bcm_state(void) { return state; }
static int scheduler_current_thread_id(void) { return 7; }
static void bcm_notify(int *q,int phase) {
    assert(q==&bcm_job.radio && state==BCM_OPEN_HOME && phase==BCM_RUNNING);
    assert(bcm_job.started==bcm_home_ready && !notifications++);
    state=phase;
}
static bool process_wait_startup(int64_t pid,int ticks) {
    assert(pid==42 && ticks==1000 && !notifications);
    return trial!=TIMEOUT;
}
static bool process_exit_status(int64_t pid,void *unused) {
    assert(pid==42 && !unused && !notifications);
    return trial==CRASH;
}
static bool battery_home_display_session_run(void *,void *);
static bool workspace_log_active(void) { return false; }
#define console_printf(...) ((void)workspace_log_active())
#include "../kernel/src/air71_connected.inc"

int64_t __real_process_lifetime_spawn(uint64_t token,const char *path,const char *args) {
    assert(token==5 && !strcmp(path,"/fat/bin/deskd"));
#ifdef SRVROS_AIR71_SAVEDCHECK
    assert(!strcmp(args,"--home-apps --wifi-saved-check") && !spawns++);
#elif defined(SRVROS_AIR71_DAILY)
    assert(!strcmp(args,"--home-apps --wifi-daily") && !spawns++);
#else
    assert(!strcmp(args,"--home-apps --wifi-connected") && !spawns++);
#endif
    return trial==NO_PID?-1:42;
}
static bool battery_home_display_session_run(void *root,void *map) {
    assert(trial!=NO_DISPLAY && root==&rsdp && map==&rsdp && !notifications);
    if(trial==REFUSED)return false;
    int64_t pid=__wrap_process_lifetime_spawn(5,"/fat/bin/deskd",
        trial==WRONG_ARGS?"--home-apps extra":"--home-apps");
    assert(!connected_done && pid==((trial==NO_PID || trial==WRONG_ARGS)?-1:42));
    if(pid>0)assert(notifications==1);
    return trial==OK;
}
int main(void) {
    rsdp.address=&rsdp;
    rsdp_request.response=memmap_request.response=&rsdp;
    for(trial=OK;trial<=UNCLEAN;trial++) {
        state=BCM_OPEN_HOME;
        notifications=spawns=0;
        bcm_job.caller=7;
        bcm_job.started=trial!=NO_DISPLAY;
        connected_done=connected_clean=bcm_home_ready=false;
        air71_connected_foreground();
        assert(connected_done && connected_clean==(trial==OK));
        assert(notifications==1 && state==BCM_RUNNING);
        assert(bcm_job.started==(trial==OK || trial==UNCLEAN));
        assert(spawns==(trial==OK || trial>=NO_PID));
    }
    puts("PASS Air7,1 supervised first frame, startup refusals and lifetime results");
}
