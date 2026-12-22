#ifndef PRO121_PROCESS_VM_H
#define PRO121_PROCESS_VM_H
#include <stdbool.h>
#include <stdint.h>

enum { PRIVATE_PAGES=5, PRIVATE_LIMIT=PRIVATE_PAGES+1 };
struct private_page {uint64_t va,pa,flags;};
bool image_heap_start(void);
bool image_drain_test(void);
bool window_stale_resume(uint64_t root);
bool image_create(uint64_t root);
bool image_records(uint64_t root,struct private_page *out,unsigned *count);
bool image_touch(unsigned turn);
bool image_denied(void);
bool image_step(void);
bool image_finish(void);
bool window_release_ready(uint64_t root);
bool window_pinned(uint64_t root);
bool image_user_start(uint64_t root,bool cancel);
_Noreturn void image_enter(void *);
bool image_user_progress(unsigned stage);
bool image_resume_peer(void);
bool image_two_blocked(void);
bool image_user_wake(void);
bool image_user_done(void);
#endif
