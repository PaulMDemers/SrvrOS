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
/* Only return true from the callback once interrupt delivery is safe. */
void s3_interrupts_rehearse_window(bool (*window)(void *), void *context);
void s3_interrupts_rehearse(void);
void s3_interrupts_log_vector1(void);

#endif
