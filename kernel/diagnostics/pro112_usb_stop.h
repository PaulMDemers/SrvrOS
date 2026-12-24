#ifndef PRO112_USB_STOP_H
#define PRO112_USB_STOP_H
#include <stdbool.h>
#include <stdint.h>

/* Only the terminal, single-CPU Pro11,2 RAM diagnostic links these. */
void pro112_init_begin(void);
void pro112_init_end(bool ready);
bool pro112_stop_fence(void);
bool pro112_stop_peers(void);
bool pro112_stop_guard(void);
bool pro112_stop_irq(void);
bool pro112_stop_pool(void);
bool pro112_stop_prepare(void);
struct pro112_stop_result {
    uint64_t events, bells, us, ticks;
    unsigned fault, writes, samples;
};
bool pro112_stop_once(bool saved,struct pro112_stop_result *out);
#endif
