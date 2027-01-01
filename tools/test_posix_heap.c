/* Stress the actual SDK heap on a fixed fake program break. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <errno.h>
#include <limits.h>
#include <string.h>

static _Alignas(4096) unsigned char region[10u<<20];
static size_t mapped;
#define PROT_READ 1
#define PROT_WRITE 2
#define MAP_PRIVATE 2
#define MAP_ANONYMOUS 32
#define MAP_FAILED ((void *)-1)
static void *mmap(void *p,size_t n,int prot,int flags,int fd,int offset) {
    assert(!p && prot==3 && flags==34 && fd==-1 && !offset);
    if (mapped || n>sizeof(region)) return MAP_FAILED;
    mapped=n;
    memset(region,0,n);
    return region;
}
static int munmap(void *p,size_t n) {
    assert(p==region && mapped==n);
    mapped=0;
    return 0;
}
static _Alignas(16) unsigned char arena[32u<<20];
static size_t used;
static void *test_sbrk(intptr_t n) {
    if (n<0 || (size_t)n>sizeof(arena)-used) return (void *)-1;
    used+=n;
    return arena+used-n;
}
static unsigned discards, refuse_discard, queries;
static long eligible=-1;
static long srv_user_memory_available(void) { ++queries;return eligible; }
static int srv_discard_pages(void *p,size_t n) {
    assert(!((uintptr_t)p%4096) && !(n%4096));
    uintptr_t base=(uintptr_t)p;
    assert((base>=(uintptr_t)arena && base+n<=(uintptr_t)arena+used) ||
           (base>=(uintptr_t)region && base+n<=(uintptr_t)region+mapped));
    discards++;
    if (refuse_discard) return -1;
    memset(p,0,n);
    return 0;
}
#define SRVROS_ALLOC_HOST_TEST
#define srv_futex_wait(...) ((void)0)
#define srv_futex_wake(...) ((void)0)
#define sbrk test_sbrk
#define malloc test_malloc
#define free test_free
#define realloc test_realloc
#define calloc test_calloc
#define aligned_alloc test_aligned_alloc
#define posix_memalign test_posix_memalign
#define malloc_usable_size test_usable
#include "../userspace/lib/src/posix_alloc.c"

static uint32_t state=317;
static uint32_t sample(void) {
    state=state*1664525+1013904223;
    return state;
}
int main(void) {
    /* A large fixed-stack image may leave less than Git's 1 MiB buffer. */
    used=sizeof(arena)-(512u<<10);
    unsigned char *buffer=test_malloc(1u<<20);
    assert(buffer && mapped && test_usable(buffer)>=(1u<<20));
    buffer[(1u<<20)-1]=1;
    test_free(buffer);
    assert(!mapped && !heap_tail);
    used=0;

    assert(!srv_memory_pressure_update(0,-1) && !srv_memory_pressure_update(1,-1));
    assert(!srv_memory_pressure_update(0,16L<<20));
    assert(srv_memory_pressure_update(0,(16L<<20)-1));
    assert(srv_memory_pressure_update(1,24L<<20) && !srv_memory_pressure_update(1,32L<<20));
    unsigned char *guard1=test_malloc(5000), *medium=test_malloc(65536), *guard2=test_malloc(5000);
    assert(guard1 && medium && guard2);
    memset(guard1,0x37,5000);memset(guard2,0x42,5000);
    test_free(medium);
    assert(queries==1 && !discards);
    eligible=10L<<20;
    for(unsigned i=0;i<8;i++) {
        medium=test_malloc(65536);assert(medium);
        memset(medium,0x92,65536);
        test_free(medium);
    }
    assert(queries==3 && discards==5 && guard1[4999]==0x37 && guard2[0]==0x42);
    eligible=40L<<20;
    for(unsigned i=0;i<4;i++)test_free(test_malloc(65536));
    unsigned recovered=discards;
    for(unsigned i=0;i<8;i++)test_free(test_malloc(65536));
    assert(recovered==discards);
    test_free(guard1);test_free(guard2);
    puts("posix heap: PASS pressure sampling, medium free discard, neighbours and recovery");
    unsigned char *p[2048]={0};
    size_t size[2048]={0};
    for (unsigned i=0;i<100000;i++) {
        unsigned k=sample()>>21;
        size_t n=1+(sample()>>20);
        if (p[k]) {
            assert(test_usable(p[k])>=size[k]);
            assert(p[k][0]==(uint8_t)k && p[k][size[k]-1]==(uint8_t)k);
            assert(!test_usable(p[k]+1));
            if (sample()>>31) {
                test_free(p[k]);p[k]=NULL;continue;
            }
            unsigned char *q=test_realloc(p[k],n);
            assert(q && q[0]==(uint8_t)k);
            p[k]=q;
        } else {
            size_t alignment=16u<<(sample()%9);
            p[k]=test_aligned_alloc(alignment,n);
            assert(p[k] && !((uintptr_t)p[k]&(alignment-1)));
        }
        size[k]=n;memset(p[k],k,n);
    }
    for (unsigned i=0;i<2048;i++) test_free(p[i]);
    assert(heap_tail==(void *)arena && heap_tail->size+sizeof(*heap_tail)==used);
    assert(!test_malloc(SIZE_MAX) && !test_malloc(sizeof(arena)));
    size_t before=used;
    for (unsigned i=0;i<10000;i++) {
        void *data=test_malloc(65536);assert(data);test_free(data);
    }
    assert(used==before);
    unsigned char *left=test_malloc(1024), *large=test_malloc(1u<<20), *right=test_malloc(1024);
    assert(left && large && right);
    memset(left,0x41,1024);memset(right,0x42,1024);
    memset(large,0x6b,1u<<20);
    refuse_discard=1;
    test_free(large);
    unsigned calls=discards;
    large=test_calloc(1u<<20,1);
    assert(large && discards==calls+1);
    for(unsigned i=0;i<(1u<<20);i++)assert(!large[i]);
    refuse_discard=0;
    assert(test_realloc(large,1024)==large);
    assert(test_realloc(large,1u<<20)==large);
    test_free(large);
    assert(discards>=calls+3 && left[1023]==0x41 && right[0]==0x42);
    test_free(left);test_free(right);
    large=test_aligned_alloc(4096,9u<<20);
    assert(large && mapped && used==before && !((uintptr_t)large%4096));
    assert(test_usable(large)>=(9u<<20));
    large[0]=73;
    assert(!test_realloc(large,64u<<20) && large[0]==73);
    assert(test_realloc(large,1024)==large && large[0]==73);
    unsigned char *grown=test_realloc(large,12u<<20);
    assert(grown && !mapped && grown[0]==73);
    test_free(grown);
    large=test_calloc(9u<<20,1);
    assert(large && !large[0] && !large[(9u<<20)-1]);
    test_free(large);
    assert(!mapped);
    for (unsigned i=0;i<HEAP_BUCKETS;i++) assert(!live[i]);
    puts("posix heap: PASS mixed sizes, alignment, realloc, coalescing, reuse and exhaustion");
    return 0;
}
