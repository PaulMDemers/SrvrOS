/* Exercise the real reset decision without hardware or disk access. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../kernel/diagnostics/pro121_efi_return.c"

enum fault { NONE, EARLY, USB, CHECKPOINT_GUARD, FINAL_GUARD, MOUNT, START,
             PAUSE, STOP, UNMOUNT, ACTIVE, CLOCK, IDLE, LAPIC };
static enum fault fault;
static unsigned checks, mounts, stops, cleanups;
static bool guard(bool usb) {
    assert(usb==(checks!=0));
    return ++checks!=(unsigned)fault;
}
void console_write(const char *s) { (void)s; }
void console_printf(const char *fmt,...) { (void)fmt; }
bool console_sync(void) { return true; }
void block_init(void) {}
void vfs_init(void) {}
void scheduler_init(void) {}
void workqueue_init(void) {}
bool scheduler_start_idle_worker(void) { return fault!=IDLE; }
bool timer_wall_init(void) { return true; }
bool lapic_init(void) { return fault!=LAPIC; }
void lapic_timer_init(uint8_t vector,uint32_t interval) { assert(vector==32 && interval==10000000); }
bool ioapic_init(void) { return true; }
void xhci_init(void) {}
void arch_enable_interrupts(void) {}
bool timer_wait_ticks_bounded(uint64_t ticks,uint64_t limit) {
    assert(ticks==5 && limit);
    return fault!=CLOCK;
}
void scheduler_enable_io_services(void) {}
bool workspace_mount(const char *uuid) {
    assert(checks==2 && !strcmp(uuid,"8adf57e0"));
    mounts++;
    return fault!=MOUNT;
}
bool workspace_log_start_capture(void) { return fault!=START; }
bool workspace_log_pause(void) { return fault!=PAUSE; }
bool workspace_log_stop(void) { stops++; return fault!=STOP; }
bool workspace_unmount(void) { cleanups++; return fault!=UNMOUNT; }
bool workspace_active(void) { return fault==ACTIVE; }

int main(void) {
    struct pro121_efi_expected x={.release=1,.nonce=2,.exited=3};
    struct pro121_receipt r={.release=1,.expected=&x,.result=PRO121_EFI_CONSISTENT,
                             .surveyed=true,.opened=4123,.closed=4123};
    for (fault=NONE;fault<=LAPIC;fault++) {
        checks=mounts=stops=cleanups=0;
        assert(pro121_save_receipt(&r,guard)==(fault==NONE));
        assert(cleanups==(mounts && fault!=MOUNT));
        assert(stops==(cleanups && fault!=START));
    }
    fault=NONE;
    checks=0;
    r.uncertain=true;
    assert(!pro121_save_receipt(&r,guard));
    r.uncertain=false;
    r.closed--;
    assert(!pro121_save_receipt(&r,guard));
    r.opened--;
    assert(!pro121_save_receipt(&r,guard));
    r.opened=r.closed=4123;
    r.release++;
    assert(!pro121_save_receipt(&r,guard));
    r.result=PRO121_EFI_READY;
    assert(!pro121_save_receipt(&r,guard));
    assert(!checks);
    puts("Pro EFI reset decision PASS");
}
