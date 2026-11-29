#ifndef SRVROS_TIMER_H
#define SRVROS_TIMER_H

#include <stdbool.h>
#include <stdint.h>

bool timer_reference_init(void);
bool timer_reference_ready(void);
/* The validated System I/O PM timer port, or zero without a reference. */
uint16_t timer_reference_port(void);
/* Read-only check of the calibrated live 100 Hz LAPIC wake source. */
bool timer_idle_wakeup_ready(void);
bool timer_wall_init(void);
int64_t timer_realtime_us(void);
uint64_t timer_monotonic_us(void);
/* Same PM reference and epoch. Caller already holds CPU0 IRQ exclusion. */
uint64_t timer_monotonic_us_irq_disabled(void);
bool timer_delay_us(uint64_t delay);
void timer_init(uint64_t frequency_hz);
void timer_handle_tick(void);
uint64_t timer_ticks(void);
/* ACPI PM timestamp at delivery of the requested tick, or zero if unavailable. */
uint64_t timer_tick_reference_us(uint64_t tick);
void timer_wait_ticks(uint64_t ticks);
bool timer_wait_ticks_bounded(uint64_t ticks, uint64_t spin_limit);

#endif
