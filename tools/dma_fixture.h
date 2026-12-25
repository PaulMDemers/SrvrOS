#include "pci_claim_fixture.h"
#include <srvros/dma.h>
#include <stdlib.h>
#define SRVROS_PMM_HOST_TEST
static uint64_t pmm_test_irq_save(void) { return 0; }
static void pmm_test_irq_restore(uint64_t flags) { (void)flags; }
#include "../kernel/src/memory/pmm.c"
void console_write(const char *s) { (void)s; }
void console_printf(const char *s,...) { (void)s; }
void halt_forever(void) { abort(); }
void latency_enter(enum latency_site site) { assert(site==LATENCY_PMM); }
void latency_leave(enum latency_site site) { assert(site==LATENCY_PMM); }

static void memory_setup(void) {
    enum { N=4096 };
    static uint8_t memory[N*PMM_FRAME_SIZE] __attribute__((aligned(4096))), used[N/8], tags[N];
    hhdm=(uintptr_t)memory;
    frame_count=N;
    bitmap=used;
    frame_tags=tags;
    memset(used,255,sizeof used);
    memset(tags,PMM_FRAME_RESERVED,sizeof tags);
    tag_counts[PMM_FRAME_RESERVED]=N;
    for (unsigned i=256;i<N;++i) {
        bitmap_set(i,false);
        set_frame_tag(i,PMM_FRAME_FREE);
    }
    inventory();
}
