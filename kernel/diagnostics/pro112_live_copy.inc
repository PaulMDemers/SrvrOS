#include "pro112_limits.h"
#if defined(SRVROS_PRO112_APPS) || defined(SRVROS_PRO112_INTERACTIVE)
#include "pro112_delta.h"
#endif
/* Shadow and scanout have identical X layout. Copy only accumulated
 * damage for this inactive slot. The initial pair is all zero. */
bool pro112_live_copy(uint64_t base,uint64_t ticket,unsigned n,const void *pair,const uint32_t *dirty) {
    if (!pair || !dirty || n>=PRO112_CLIENT_LIMIT || !retain112 || !pro112_pinned(base,ticket) ||
        !pattern_mapping(base)) return false;
    unsigned slot=n&1;
    const uint64_t *src=(const uint64_t *)pair+slot*M112_WORDS;
    uint64_t *dst=(uint64_t *)pmm_phys_to_virt(base)+slot*M112_WORDS;
    for (unsigned t=0;t<5175;t++) {
        if (!(dirty[t/23]&(1u<<(t%23)))) {
            if (n<2) return false;
            continue;
        }
        unsigned off=t*512;
#if defined(SRVROS_PRO112_APPS) || defined(SRVROS_PRO112_INTERACTIVE)
        if (n>=2) {
            uint64_t mask=delta112.lines[t];
            if (!mask) return false;
            for (uint64_t bits=mask;bits;bits&=bits-1) {
                unsigned line=off+8*__builtin_ctzll(bits);
                for (unsigned i=0;i<8;i++) dst[line+i]=src[line+i];
            }
            for (uint64_t bits=mask;bits;bits&=bits-1)
                __asm__ volatile("clflush (%0)"::"r"(dst+off+8*__builtin_ctzll(bits)):"memory");
            continue;
        }
#endif
        for (unsigned i=0;i<512;i++) dst[off+i]=src[off+i];
        for (unsigned i=0;i<512;i+=8)
            __asm__ volatile("clflush (%0)"::"r"(dst+off+i):"memory");
    }
    __asm__ volatile("mfence":::"memory");
    return pro112_pinned(base,ticket);
}
bool pro112_live_finish(uint64_t base,uint64_t ticket,const void *pair,unsigned n) {
    if (!retain112 || !pro112_pinned(base,ticket) || !pattern_mapping(base)) return false;
    const volatile uint64_t *data=pmm_phys_to_virt(base);
    for (unsigned i=0;i<(n<2 ? n : 2)*M112_WORDS;i++)
        if (data[i]!=((const uint64_t *)pair)[i]) return false;
    return true;
}
/* Sole-root again, after the firmware latch and final coverage proof. */
bool pro112_live_clear(uint64_t base,uint64_t ticket) {
    if (!retain112 || !pro112_pinned(base,ticket) || !pattern_mapping(base)) return false;
    volatile uint64_t *data=pmm_phys_to_virt(base);
    for (unsigned i=0;i<PATTERN_WORDS;i++) data[i]=0;
    return pattern_compare(data,true)==PATTERN_WORDS;
}
