#pragma once
#include <stdbool.h>
#include <stdint.h>

/* Test oracle, never a grant. FreeBSD bhnd PCIe2 reserves bits 63:62
 * for client translation. Linux BCMA selects DMA64 CMT with IOST bit
 * 12. Model only a 32-bit host address with zero address extension.
 * Reject unsupported inputs before any narrowing or page-table walk. */
static inline uint64_t predicted_iova(uint32_t control,uint32_t low,uint32_t high,uint32_t bytes) {
    const uint64_t client=UINT64_C(0x8000000000000000);
    const uint64_t select=UINT64_C(0xc000000000000000);
    uint64_t address=((uint64_t)high<<32)|low;
    if((address&select)!=client || (control&0x30000) || !bytes)return UINT64_MAX;
    uint64_t offset=address-client;
    if(offset>UINT32_MAX || bytes-1>UINT32_MAX-offset)return UINT64_MAX;
    return offset;
}
