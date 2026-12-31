#ifndef SRVROS_BLOCK_IRQ_H
#define SRVROS_BLOCK_IRQ_H
#include <stdint.h>

#ifdef SRVROS_BLOCK_HOST_TEST
uint64_t block_test_irq_save(void);
void block_test_irq_restore(uint64_t flags);
#endif

static inline uint64_t irq_save(void) {
#ifdef SRVROS_BLOCK_HOST_TEST
    return block_test_irq_save();
#else
    uint64_t flags;
    __asm__ volatile ("pushfq; popq %0; cli" : "=r"(flags) : : "memory");
    return flags;
#endif
}

static inline void irq_restore(uint64_t flags) {
#ifdef SRVROS_BLOCK_HOST_TEST
    block_test_irq_restore(flags);
#else
    if (flags & (1ull << 9)) __asm__ volatile ("sti" : : : "memory");
#endif
}

#endif
