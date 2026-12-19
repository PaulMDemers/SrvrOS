#pragma once
/* Private interactive kernel, serialized on the boot CPU with IRQs off.
 * 1 = dispatch (head observation, first contact, motion, flags)
 * 2 = dequeue (oldest, newest, aggregate motion, buttons)
 * 3 = accepted frame (entry, arm, sequence, reserved). */
#include <stdint.h>
static inline uint64_t ptr112_xy(int32_t x,int32_t y) {
    return ((uint64_t)(uint32_t)x<<32)|(uint32_t)y;
}
void ptr112_record(unsigned kind,uint64_t now,uint64_t a,uint64_t b,uint64_t c,unsigned flags);
static inline unsigned ptr112_mode(unsigned frame) { return (frame/120)&1; }
void ptr112_peek(unsigned frame);
void ptr112_ring_dump(void);
