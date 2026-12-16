#ifndef SRVROS_FS_GUARD_H
#define SRVROS_FS_GUARD_H
#include <srvros/scheduler.h>

static inline uint64_t fs_irq_save(void) {
#if defined(SRVROS_FS_HOST_TEST) || defined(SRVROS_EXFAT_HOST_TEST)
    return 0;
#else
    uint64_t flags;
    __asm__ volatile ("pushfq; popq %0; cli" : "=r"(flags) : : "memory");
    return flags;
#endif
}
static inline void fs_irq_restore(uint64_t flags) {
#if !defined(SRVROS_FS_HOST_TEST) && !defined(SRVROS_EXFAT_HOST_TEST)
    if (flags & (1ull << 9)) __asm__ volatile ("sti" : : : "memory");
#else
    (void)flags;
#endif
}
struct fs_scope { uint64_t irq;bool services; };
static inline bool fs_scope_enter(struct fs_scope *scope) {
    scope->irq=fs_irq_save();scope->services=scheduler_io_begin();
    if(!scope->services && scheduler_io_active()) {
        fs_irq_restore(scope->irq);return false;
    }
    return true;
}
static inline void fs_scope_leave(struct fs_scope *scope) {
    if(scope->services)scheduler_io_end();
    fs_irq_restore(scope->irq);
}

#endif
