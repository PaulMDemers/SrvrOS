#include <stddef.h>
#include <srvros/console.h>
#include <srvros/s3_interrupts.h>
#include <srvros/scheduler.h>
#include <srvros/timer.h>
#include "irq.h"
#include "descriptor_tables.h"
#include "lapic.h"

#define DEBUG_ENABLED 0x20ffu /* DR7 general-detect and breakpoint enables. */

static bool interrupts_masked(void) {
    uint64_t flags;
    __asm__ volatile ("pushfq; popq %0" : "=r"(flags));
    return !(flags & (1ull << 9));
}

static bool read_state(struct s3_interrupt_state *state) {
    *state = (struct s3_interrupt_state){0};
    __asm__ volatile ("mov %%dr6,%0; mov %%dr7,%1" : "=r"(state->dr6), "=r"(state->dr7));
    state->pic_mask = irq_legacy_pic_mask();
    return lapic_s3_read_routing(&state->task_priority, &state->lint0, &state->lint1);
}

static void log_state(const char *phase, const struct s3_interrupt_state *state, bool routing) {
    console_printf("s3-interrupts: phase=%s dr6=%x dr7=%x pic_mask=%x tpr=%x lint0=%x lint1=%x routing=%u\n",
        phase, state->dr6, state->dr7, (uint64_t)state->pic_mask, (uint64_t)state->task_priority,
        (uint64_t)state->lint0, (uint64_t)state->lint1, (uint64_t)routing);
}

bool s3_interrupts_capture(struct s3_interrupt_state *state, const char *phase) {
    if (!interrupts_masked()) return false;
    bool routing = read_state(state);
    log_state(phase, state, routing);
    return routing && !(state->dr7 & DEBUG_ENABLED);
}

static bool restore(const struct s3_interrupt_state *saved, const char *phase) {
    if (!interrupts_masked() || (saved->dr7 & DEBUG_ENABLED)) return false;
    struct s3_interrupt_state firmware, restored;
    bool routing = read_state(&firmware);
    if (phase) log_state(phase, &firmware, routing);
    if (!routing) return false;

    __asm__ volatile ("mov %0,%%dr7; mov %1,%%dr6" : : "r"(saved->dr7), "r"(saved->dr6) : "memory");
    bool pic = irq_s3_restore_legacy_pic(saved->pic_mask);
    bool lapic = lapic_s3_restore_routing(saved->task_priority, saved->lint0, saved->lint1);
    bool timer = pic && lapic && lapic_resume_timer();
    bool valid = read_state(&restored);
    if (phase) log_state("restored", &restored, valid);
    bool debug = restored.dr6 == saved->dr6 && restored.dr7 == saved->dr7;
    if (phase) console_printf("s3-interrupts: pic_restored=%u lapic_restored=%u timer_restored=%u debug_restored=%u\n",
        (uint64_t)pic, (uint64_t)lapic, (uint64_t)timer, (uint64_t)debug);
    return valid && timer && debug;
}

extern void s3_sample_timer(void);
extern void s3_sample_other(void);
volatile uint32_t s3_sample_vector;

static bool isolated_tick(void) {
    struct lapic_vector_state state;
    if (!lapic_vector_snapshot(IRQ_VECTOR_BASE, &state) || (state.bits & 5)) return false;
    s3_sample_vector=0;
    __asm__ volatile ("sti" : : : "memory");
    for (unsigned spin=0; !s3_sample_vector && spin<10000000; ++spin)
        __asm__ volatile ("pause");
    __asm__ volatile ("cli" : : : "memory");
    if (s3_sample_vector!=IRQ_VECTOR_BASE ||
        !lapic_vector_snapshot(IRQ_VECTOR_BASE, &state) || (state.bits & 5)!=1) return false;
    lapic_send_eoi();
    return lapic_vector_snapshot(IRQ_VECTOR_BASE, &state) && !(state.bits & 5);
}

/* With the scheduler parked, prove fresh local interrupt delivery
 * without invoking the scheduler, network timers, console or drivers.
 * Discard the first edge, which might have been pending at entry. */
enum s3_probe_result s3_interrupts_probe(const struct s3_interrupt_state *saved) {
    if (!saved || !interrupts_masked() || !scheduler_s3_parked() || !timer_reference_ready() ||
        saved->pic_mask!=UINT16_MAX || saved->task_priority ||
        !(saved->lint0 & (1u<<16)) || !(saved->lint1 & (1u<<16))) return S3_PROBE_GUARD;
    if (!restore(saved, NULL)) return S3_PROBE_RESTORE;
    uint64_t before=timer_ticks();
    bool selected=idt_s3_select(true,s3_sample_timer,s3_sample_other);
    bool delivered=selected && isolated_tick() && isolated_tick() && isolated_tick();
    bool changed=false;
    bool stopped=lapic_pause_periodic_timer(&changed) && changed && lapic_periodic_timer_paused();
    bool original=selected && idt_s3_select(false,NULL,NULL);
    if (!original || !stopped || !delivered || !interrupts_masked() ||
        !scheduler_s3_parked() || timer_ticks()!=before || irq_legacy_pic_mask()!=UINT16_MAX)
        return S3_PROBE_DELIVERY;
    return S3_PROBE_OK;
}

bool s3_interrupts_restore(const struct s3_interrupt_state *saved) {
    return restore(saved, "firmware-wake");
}

bool s3_interrupts_check_timer(void) {
    if (!interrupts_masked() || !scheduler_s3_parked()) return false;
    uint64_t before = timer_ticks();
    __asm__ volatile ("sti" : : : "memory");
    bool delivered = timer_wait_ticks_bounded(2, 10000000);
    __asm__ volatile ("cli" : : : "memory");
    console_printf("s3-interrupts: timer_delivered=%u ticks=%u\n",
        (uint64_t)delivered, timer_ticks() - before);
    return delivered;
}

/* Awake, storage-only callback. Keep USB halted and the scheduler parked
 * through delivery. A tick already pending at CLI cannot prove a restart. */
bool s3_interrupts_pause(struct s3_timer_window *window) {
    if (window->parked || !interrupts_masked() || !timer_reference_ready() || !scheduler_s3_park()) {
        console_write("s3-irq: refused=park\n");
        return false;
    }
    window->parked = true;
    bool ready = s3_interrupts_capture(&window->saved, "awake-before") &&
        window->saved.pic_mask == 0xffff && window->saved.task_priority == 0;
    window->stopped = ready && lapic_pause_periodic_timer(&window->changed);
    console_printf("s3-irq: parked=1 ready=%u stopped=%u\n", (uint64_t)ready, (uint64_t)window->stopped);
    return window->stopped;
}

bool s3_interrupts_finish(struct s3_timer_window *window, bool safe) {
    bool restored = window->changed && restore(&window->saved, "awake-paused");
    bool delivered = restored && safe && s3_interrupts_check_timer();
    if (!safe || (window->changed && !delivered)) {
        console_write(!safe ? "s3-irq: unsafe interrupt handback. Photograph the screen and restart manually.\n" :
                      "s3-irq: timer recovery failed. Photograph the screen and restart manually.\n");
        console_sync();
        for (;;) __asm__ volatile ("cli; hlt");
    }
    if (!window->parked) return false;
    scheduler_s3_unpark();
    bool ok = window->stopped && delivered && !scheduler_s3_parked();
    *window = (struct s3_timer_window){0};
    console_printf("s3-irq: unparked=%u pass=%u sleep=0\n", (uint64_t)!scheduler_s3_parked(), (uint64_t)ok);
    return ok;
}

void s3_interrupts_rehearse(void) {
    struct s3_timer_window window = {0};
    s3_interrupts_pause(&window);
    s3_interrupts_finish(&window, true);
}

void s3_interrupts_log_vector1(void) {
    struct s3_interrupt_state state;
    bool routing = read_state(&state);
    log_state("vector-1", &state, routing);
}
