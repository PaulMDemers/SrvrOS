#ifndef PRO121_JITTER_H
#define PRO121_JITTER_H
#include <stdint.h>
enum { JITTER_BLIT=5, JITTER_SITES=6 };
void jitter_mask_begin(unsigned site);
void jitter_mask_end(unsigned site);
uint64_t jitter_enter(uint64_t vector, uint64_t number, unsigned user, uint64_t flags);
void jitter_leave(uint64_t token);
enum { WIN_YIELD, WIN_RESUME, WIN_SWITCH, WIN_SLEEP, WIN_WAKE, WIN_HALT, WIN_RETURN, WIN_EVENTS };
enum { WIN_FRAMEBUFFER=1, WIN_CREATE, WIN_BLIT, WIN_COPY };
void window_begin(unsigned kind);
void window_end(void);
void window_event(unsigned event);
void window_checkpoint(void);
unsigned window_yield(unsigned tag);
void window_resume(unsigned tag);
struct yield_mark { uint64_t start, epoch, switches, ticks; };
struct yield_mark pro121_yield_begin(void);
void pro121_yield_end(struct yield_mark mark,unsigned tag,unsigned kind);
uint64_t pro121_startup_stamp(void);
void pro121_open_request(const char *path);
void pro121_open_return(unsigned success);
void pro121_startup_blit(unsigned entering);
#ifdef SRVROS_PRO121_DEFER
unsigned pro121_defer_first(void);
void pro121_defer_admitted(void);
#endif
void pro121_startup_report(void);
struct combined_counts { uint64_t halts,wakes,switches,irqs; };
struct combined_counts pro121_counts(void);
void pro121_frame_ticks(unsigned index,uint64_t start,uint64_t end);
#ifdef SRVROS_PRO121_SURFACE250
unsigned pro121_surface_begin(unsigned held);
void pro121_surface_end(unsigned token,int64_t result);
#endif
unsigned pro121_frame_begin(unsigned held);
void pro121_frame_end(unsigned token,int64_t result);
#endif
