#ifndef PRO121_JITTER_H
#define PRO121_JITTER_H
#include <stdint.h>
enum { JITTER_BLIT=5, JITTER_SITES=6 };
void jitter_mask_begin(unsigned site);
void jitter_mask_end(unsigned site);
uint64_t jitter_enter(uint64_t vector, uint64_t number, unsigned user);
void jitter_leave(uint64_t token);
#endif
