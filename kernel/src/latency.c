#ifdef SRVROS_PRO121_JITTER
#include "arch/x86_64/pro121_jitter.h"
#endif
/* Opt-in diagnostics for this single-CPU kernel. No allocation or logging in
 * the measured paths. Reference reads add overhead to the reported intervals. */
#include <srvros/latency.h>
#include <srvros/timer.h>
#include <stddef.h>

static struct latency_stats measured;
static uint64_t starts[LATENCY_SITE_COUNT], depths[LATENCY_SITE_COUNT];
static uint64_t last_tick, last_poll;
static bool have_tick, have_poll;
static uint64_t save_irq(void) {
#ifdef SRVROS_LATENCY_HOST_TEST
    return 0;
#else
    uint64_t flags;
    __asm__ volatile ("pushfq; popq %0; cli" : "=r"(flags) : : "memory");
    return flags;
#endif
}
static void restore_irq(uint64_t flags) {
#ifdef SRVROS_LATENCY_HOST_TEST
    (void)flags;
#else
    if (flags & (1ull << 9)) __asm__ volatile ("sti" : : : "memory");
#endif
}
static void record(struct latency_sample *sample, uint64_t us) {
    sample->count++;
    sample->total_us += us;
    if (us > sample->max_us) sample->max_us = us;
    if (us >= 1000) sample->over_1ms++;
    if (us >= 10000) sample->over_10ms++;
}
void latency_work_record(enum latency_work_site site,uint64_t start,bool entry_masked) {
    if(!start || (unsigned)site>=LATENCY_WORK_COUNT)return;
    uint64_t flags=save_irq();
    if(measured.enabled) {
        uint64_t now=timer_monotonic_us();
        if(now>=start) {record(&measured.work[site],now-start);measured.work_entry_masked[site]+=entry_masked;}
    }
    restore_irq(flags);
}
void latency_enter(enum latency_site site) {
#ifdef SRVROS_PRO121_JITTER
    if(site!=LATENCY_AHCI && (unsigned)site<LATENCY_SITE_COUNT) jitter_mask_begin(site);
#endif
    if (!measured.enabled || (unsigned)site >= LATENCY_SITE_COUNT) return;
    if (depths[site]++ == 0) starts[site] = timer_monotonic_us();
}
void latency_leave(enum latency_site site) {
#ifdef SRVROS_PRO121_JITTER
    if(site!=LATENCY_AHCI && (unsigned)site<LATENCY_SITE_COUNT) jitter_mask_end(site);
#endif
    if (!measured.enabled || (unsigned)site >= LATENCY_SITE_COUNT || !depths[site]) return;
    if (--depths[site] == 0) record(&measured.critical[site], timer_monotonic_us() - starts[site]);
}
void latency_tick(uint64_t now) {
    if (!measured.enabled) return;
    if (have_tick) record(&measured.tick_gap, now - last_tick);
    last_tick = now;
    have_tick = true;
}
void latency_input_poll(uint64_t now) {
    uint64_t flags = save_irq();
    if (measured.enabled) {
        if (have_poll) record(&measured.input_poll_gap, now - last_poll);
        last_poll = now;
        have_poll = true;
    }
    restore_irq(flags);
}
bool latency_reset(void) {
    uint64_t flags = save_irq();
    measured = (struct latency_stats){0};
    for (unsigned i = 0; i < LATENCY_SITE_COUNT; i++) depths[i] = starts[i] = 0;
    have_tick = have_poll = false;
    measured.enabled = timer_reference_ready();
    bool enabled = measured.enabled;
    restore_irq(flags);
    return enabled;
}
void latency_stop(void) {
    uint64_t flags = save_irq();
    measured.enabled = false;
    restore_irq(flags);
}
void latency_snapshot(struct latency_stats *out) {
    if (out == NULL) return;
    uint64_t flags = save_irq();
    *out = measured;
    restore_irq(flags);
}

static uint64_t owner_start;
uint64_t latency_clock(void) { return measured.enabled ? timer_monotonic_us() : 0; }
void latency_gate(uint64_t start,uint64_t syscall) {
    if(!measured.enabled || !start) return;
    uint64_t flags=save_irq(),us=timer_monotonic_us()-start;
    if(us>measured.io_gate.max) measured.longest_gate_syscall=syscall;
    perf_record(&measured.io_gate,us); restore_irq(flags);
}
void latency_owner_begin(void) { owner_start=latency_clock(); }
void latency_owner_end(void) {
    if(measured.enabled && owner_start) perf_record(&measured.io_owner,timer_monotonic_us()-owner_start);
}
void latency_usb(uint64_t bytes,uint8_t opcode) {
    if(!measured.enabled) return;
    measured.usb_commands++; measured.usb_bytes+=bytes; if(opcode==0x35) measured.usb_flushes++;
}
