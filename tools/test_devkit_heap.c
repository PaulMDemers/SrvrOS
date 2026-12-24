/* Exercise the optional allocator independently of the host's C runtime. */
#include <stdint.h>
#include <stddef.h>
#include <errno.h>
#include <string.h>

#define ALIGNMENT 16
#define HEAP_CHUNK_SIZE 65536
static unsigned char arena[8 * 1024 * 1024];
static size_t high = 3;

static void *test_sbrk(intptr_t increment) {
    if (increment < 0 || (size_t)increment > sizeof(arena) - high)
        return (void *)-1;
    void *p = arena + high;
    high += (size_t)increment;
    return p;
}
#define sbrk test_sbrk
#define malloc test_malloc
static void heap_lock(void) {}
static void heap_unlock(void) {}
static size_t align_size(size_t size) { return (size + 15) & ~(size_t)15; }
#include "devkit/heap.inc"

#define CHECK(expr) do { if (!(expr)) return __LINE__; } while (0)
int main(void) {
    static unsigned char *p[40000];
    for (size_t i = 0; i < 40000; i++) {
        p[i] = test_malloc(i % 113);
        CHECK(p[i] && !((uintptr_t)p[i] & 15));
        memset(p[i], i, i % 113);
    }
    size_t peak = high;
    for (size_t n = 0; n < 40000; n++) {
        size_t i = (n * 32749) % 40000;
        struct block_header *b = find_heap_block(p[i]);
        CHECK(b && b->size >= i % 113);
        for (size_t j = 0; j < i % 113; j++) CHECK(p[i][j] == (unsigned char)i);
        release_block(b);
        CHECK(!find_heap_block(p[i]));
    }
    CHECK(first_block == last_block);
    CHECK(test_malloc(peak / 2) && high == peak);
    CHECK(!test_malloc(SIZE_MAX) && errno == ENOMEM);
    CHECK(!test_malloc(sizeof arena) && errno == ENOMEM);
    return 0;
}
