#ifndef SRVROS_MEMORY_PRESSURE_H
#define SRVROS_MEMORY_PRESSURE_H
#include <stdint.h>

/* Counts overlap. None promises a contiguous run or reserves a frame. */
#define PMM_DEFAULT_MIN_PHYSICAL (1ull << 20)
#define VMM_PAGE_TABLE_MIN_PHYSICAL (32ull << 20)
#define PROCESS_USER_PAGE_MIN_PHYSICAL (64ull << 20)
struct frame_supply {
    uint64_t general, tables, user;
};
struct frame_supply pmm_supply(void);
void pmm_return_heap_frames(uint64_t physical, uint64_t count);
uint64_t heap_trim(uint64_t minimum, uint64_t target);
#endif
