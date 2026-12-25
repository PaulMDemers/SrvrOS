/* Only linked into the dedicated CPU0 inventory, before USB and AP
 * startup. Keep the service reserved through reset, including on error. */
#include "pro112_smc_timer.h"

extern bool pro112_drain_hold(void);

static uint64_t inventory_guard(void *ctx) {
    (void)ctx;
    if (!initialized || working || stopping || !timer_reference_ready() ||
        !pro112_drain_hold()) return 0;
    return timer_monotonic_us();
}

static bool timer_inventory(struct smc_io io, struct pro112_timer_sample *out) {
    if (initialized || working || stopping || !display_profile_is_pro112_board() ||
        !timer_reference_ready() || !target() || expected_fans!=2) return false;
    initialized=true;
    smc_transport_init(&transport,io);
    struct pro112_timer_reader reader={.transport=&transport,.guard=inventory_guard};
    return pro112_timer_sample(&reader,out);
}

void pro112_smc_inventory(void) {
    struct pro112_timer_sample s;
    if (!timer_inventory((struct smc_io){0,status,data,command,argument},&s)) {
        console_write("pro112-timer: refused\n");
        return;
    }
    console_printf("pro112-timer: begin=%u end=%u job_flags=%u timer_flags=%u job=%u hi=%u lo=%u writes=0\n",
                   s.start_us,s.end_us,(uint64_t)s.job_flags,(uint64_t)s.timer_flags,
                   (uint64_t)s.job,(uint64_t)(s.remaining>>8),(uint64_t)(s.remaining&255));
}
