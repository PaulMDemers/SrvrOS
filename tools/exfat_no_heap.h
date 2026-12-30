/* Direct, unjournaled I/O fixtures must never allocate undo staging. */
#include <assert.h>
#include <stdint.h>

void *kmalloc(uint64_t bytes) {
    (void)bytes;
    assert(0 && "unexpected heap allocation during ordinary exFAT I/O");
    return NULL;
}
