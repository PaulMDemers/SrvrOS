#pragma once
#include <stdint.h>
#include <stdbool.h>

/* Logical pixels. A pair of adjacent physical pixels shares each sample. */
enum { C112_W=1440, C112_H=900, C112_FRAMES=300 };
struct c112_damage { unsigned left,top,right,bottom; };
extern uint32_t c112_pixels[2][C112_H][C112_W];
bool c112_init(void);
bool c112_render(unsigned frame,struct c112_damage *damage);
#ifdef SRVROS_PMM_HOST_TEST
void c112_check_full(const uint64_t *slot);
#endif
