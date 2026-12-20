#ifndef PRO121_EFI_SNAPSHOT_H
#define PRO121_EFI_SNAPSHOT_H
#include "pro121_efi_import.h"

struct pro121_reader {
    bool (*cpu)(uint32_t *id,uint32_t *smi);
    uint32_t (*config)(unsigned offset);
    /* One read-only page window per call. Close it even on failure. */
    bool (*words)(unsigned offset,unsigned count,uint32_t *out);
    bool synthetic;
};
static inline uint64_t pro121_ticks(void) {
    uint32_t lo,hi;
    __asm__ volatile("lfence; rdtsc; lfence":"=a"(lo),"=d"(hi)::"memory");
    return ((uint64_t)hi<<32)|lo;
}
#ifdef PRO121_FIRST
bool pro121_table_equal(const uint64_t *,unsigned);
#endif
bool pro121_collect(const struct pro121_reader *,struct pro121_efi_expected *);
#endif
