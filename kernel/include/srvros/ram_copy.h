#ifndef SRVROS_RAM_COPY_H
#define SRVROS_RAM_COPY_H
#include <stddef.h>

/* Non-overlapping, ordinary RAM only. Never use for MMIO. Copy exactly the
 * validated extent without borrowing an interrupted thread's SIMD state. */
static inline void ram_copy(void *dst, const void *src, size_t bytes) {
#if defined(__x86_64__)
    __asm__ volatile("cld; rep movsb" : "+D"(dst), "+S"(src), "+c"(bytes) :: "memory", "cc");
#else
    __builtin_memcpy(dst,src,bytes);
#endif
}
#endif
