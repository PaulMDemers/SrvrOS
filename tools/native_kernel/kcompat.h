/* Freestanding dialect used only by the guest's x86-64 kernel build. */
#include <stdint.h>
#include <stddef.h>
#define _Alignas(x) __attribute__((aligned(x)))
#define _Alignof(x) __alignof__(x)
#define _Noreturn __attribute__((noreturn))
#define __builtin_offsetof offsetof
#define __builtin_trap() __asm__ volatile("ud2")
#define __builtin_unreachable() __builtin_trap()
#define __builtin_memcpy memcpy
#define __builtin_memmove memmove
#define __builtin_memset memset
#define __builtin_memcmp memcmp
#define UINT16_C(x) x
#define UINT8_C(x) x
#define UACPI_POINTER_SIZE 8
#define UACPI_NATIVE_MMIO
#define UACPI_REDUCED_HARDWARE
void *memcpy(void *,const void *,size_t);
void *memmove(void *,const void *,size_t);
void *memset(void *,int,size_t);
int memcmp(const void *,const void *,size_t);

/* Aligned x86-64 loads and stores, with a full barrier after stores.
 * TinyCC emits expressions in source order. */
#define __atomic_load_n(p,o) (*(volatile __typeof__(*(p)) *)(p))
#define __atomic_store_n(p,v,o) do { *(volatile __typeof__(*(p)) *)(p)=(v); __atomic_thread_fence(o); } while(0)
#define __atomic_thread_fence(o) __asm__ volatile("mfence" ::: "memory")
#define __atomic_test_and_set(p,o) k_xchg(p,1)
#define __atomic_exchange_n(p,v,o) k_xchg(p,v)
#define __atomic_clear(p,o) __atomic_store_n(p,0,o)
#define __atomic_compare_exchange_n(p,e,v,w,s,f) k_cas(p,e,v,sizeof(*(p)))
#define __atomic_fetch_sub(p,v,o) k_sub(p,v,sizeof(*(p)))
#define __atomic_fetch_and(p,v,o) k_and(p,v,sizeof(*(p)))
#define __atomic_fetch_or(p,v,o) k_or(p,v)
int k_cas(volatile void *,void *,uint64_t,size_t);
unsigned k_xchg(volatile void *,unsigned);
uint64_t k_sub(volatile void *,uint64_t,size_t);
uint64_t k_and(volatile void *,uint64_t,size_t);
void k_or(volatile void *,uint64_t);
int k_rdrand(uint64_t *);
void k_fxsave(void *);
void k_fxrstor(const void *);
#define __atomic_add_fetch(p,v,o) ((uint32_t)(k_sub(p,-(v),sizeof(*(p)))+(v)))
#define __atomic_sub_fetch(p,v,o) ((uint32_t)(k_sub(p,v,sizeof(*(p)))-(v)))
#define __builtin_ffsll k_ffs
#define __builtin_ctz(x) (k_ffs((unsigned)(x)) - 1)
#define __builtin_clzll k_clz
int k_ffs(uint64_t);
int k_clz(uint64_t);
void k_ldmxcsr(const void *);
