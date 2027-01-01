#ifndef SRVROS_S3_INTERRUPTS_H
#define SRVROS_S3_INTERRUPTS_H

#include <stdbool.h>
#include <stdint.h>

struct s3_interrupt_state {
    uint32_t task_priority, lint0, lint1;
    uint64_t dr6, dr7;
    uint16_t pic_mask;
};

bool s3_interrupts_capture(struct s3_interrupt_state *state, const char *phase);
bool s3_interrupts_restore(const struct s3_interrupt_state *state);
bool s3_interrupts_check_timer(void);
enum s3_probe_result { S3_PROBE_GUARD, S3_PROBE_RESTORE, S3_PROBE_DELIVERY, S3_PROBE_OK };
enum s3_probe_result s3_interrupts_probe(const struct s3_interrupt_state *saved);
struct s3_timer_window {
    struct s3_interrupt_state saved;
    bool parked, changed, stopped;
};
/* Always finish a pause attempt, even after a failed timer readback.
 * Only permit timer delivery after the caller has disarmed wake sources. */
bool s3_interrupts_pause(struct s3_timer_window *window);
bool s3_interrupts_finish(struct s3_timer_window *window, bool safe);
void s3_interrupts_rehearse(void);
void s3_interrupts_log_vector1(void);

#endif
