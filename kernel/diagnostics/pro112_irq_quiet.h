#ifndef SRVROS_PRO112_IRQ_QUIET_H
#define SRVROS_PRO112_IRQ_QUIET_H
#include <stdbool.h>
#include <stdint.h>
struct pro112_bank { uint32_t isr, irr, tmr; };
bool pro112_irq_bank(unsigned bank, struct pro112_bank *out);

/* Private CPU0 trial only. There is no rearm or success grant. */
void pro112_irq_begin(void);
unsigned pro112_irq_first(void);
bool pro112_irq_intact(void);
bool pro112_irq_check(unsigned phase);
void pro112_peer_before_log(void);
#endif
