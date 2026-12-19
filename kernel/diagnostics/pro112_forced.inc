/* Linked only into the disposable owner-exit image. Inject after returning
 * from the broker, never while a service window or latch poll is active. */
#include <srvros/syscall_numbers.h>
static struct {
    unsigned frame;
    bool sent,cleanup,in_cleanup,automatic,idle;
} forced112;
extern bool __real_display_present_frame(uint64_t);
extern void __real_console_release_framebuffer_mute_owner(uint64_t);

bool __wrap_display_present_frame(uint64_t pid) {
    bool ok=__real_display_present_frame(pid);
    if (ok && broker112.active && !broker112.fault && !forced112.frame &&
        broker112.frames==90 && pid && pid==broker112.pid &&
        process_pid(process_current())==pid && display_access_pinned(&broker112.token) &&
        display_present_owned_staging(pid) && !process_should_exit_current()) {
        forced112.frame=broker112.frames;
        forced112.sent=process_signal_pid(pid,SRV_SIGNAL_KILL);
    }
    return ok;
}
void __wrap_console_release_framebuffer_mute_owner(uint64_t pid) {
    bool observe=forced112.sent && !forced112.cleanup && broker112.active &&
        pid==broker112.pid && process_pid(process_current())==pid &&
        process_should_exit_current() && process_current_kill_status()==128+SRV_SIGNAL_KILL;
    if (observe) forced112.cleanup=forced112.in_cleanup=true;
    __real_console_release_framebuffer_mute_owner(pid);
    if (observe) {
        forced112.in_cleanup=false;
        forced112.idle=!broker112.active && broker112.ends==1 &&
            broker112.stage_free && !display_present_owned_staging(pid);
    }
}
