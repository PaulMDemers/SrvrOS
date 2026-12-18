#ifndef PRO121_JITTER_H
#define PRO121_JITTER_H
#include <stdint.h>
enum { JITTER_BLIT=5, JITTER_SITES=6 };
void jitter_mask_begin(unsigned site);
void jitter_mask_end(unsigned site);
uint64_t jitter_enter(uint64_t vector, uint64_t number, unsigned user);
void jitter_leave(uint64_t token);
enum { WIN_YIELD, WIN_RESUME, WIN_SWITCH, WIN_SLEEP, WIN_WAKE, WIN_HALT, WIN_RETURN, WIN_EVENTS };
enum { WIN_FRAMEBUFFER=1, WIN_CREATE, WIN_BLIT, WIN_COPY };
void window_begin(unsigned kind);
void window_end(void);
void window_event(unsigned event);
void window_checkpoint(void);
unsigned window_yield(unsigned tag);
void window_resume(unsigned tag);
#endif
