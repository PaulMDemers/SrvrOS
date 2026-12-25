/* Private RAM trial. Keep identity addresses on the existing USB path.
 * The synthetic table links below are never CPU pointers or hardware roots. */
#include "pro112_usb_plan.h"
#include <srvros/console.h>
#include <srvros/pmm.h>
#include <srvros/vtd_legacy.h>

enum { CAPACITY = 128, TABLES = 11, WORDS = 512, RID = 0xa0 };
#define PAGE 4096ull
#define MODEL_BASE (1ull << 38)
static uint64_t image[TABLES*WORDS] __attribute__((aligned(4096)));
static struct {
    uint64_t base;
    unsigned pages, visited, tables, next;
    bool attempted, failed, ordinary;
    bool seen[CAPACITY];
    unsigned order[CAPACITY];
} plan;

/* Activation follows the delayed fence and third paired census. Never
 * switch allocators for a controller that already has allocations. */
void pro112_usb_begin(void) {
    if (plan.attempted || plan.ordinary) {
        plan.failed = true;
        return;
    }
    plan.attempted = true;
#ifdef SRVROS_PRO112_USBSPAN
    /* Keep clear of the low LPC/SMBus reservation observed on Ubuntu,
     * and below the previous firmware table extents on this unit. */
    const uint64_t minimum = 1ull<<24, end = 0x7af7a000;
    uint64_t base = pmm_alloc_frames_above_tagged(CAPACITY, minimum, PMM_FRAME_DMA_PINNED);
#else
    const uint64_t minimum = PAGE, end = 1ull<<32;
    uint64_t base = pmm_alloc_frames_tagged(CAPACITY, PMM_FRAME_DMA_PINNED);
#endif
    if (base < minimum || (base & (PAGE-1)) || base > end - CAPACITY*PAGE ||
        !pmm_frames_have_tag(base, CAPACITY, PMM_FRAME_DMA_PINNED)) {
        plan.failed = true;
        return;
    }
    plan.base = base;
}

#ifdef SRVROS_PRO112_USBSPAN
uint64_t pro112_usb_issued(uint64_t *pages) {
    *pages = plan.pages;
    return plan.base;
}
#endif

uint64_t pro112_usb_pages(uint64_t count) {
    if (!plan.base) {
        plan.ordinary = true;
        return pmm_alloc_frames_tagged(count, PMM_FRAME_DMA);
    }
    /* The expected controller, including its scratchpad array, uses
     * single pages only. No recycling or growth after the first walk. */
    if (count != 1 || plan.pages >= CAPACITY || plan.next) {
        plan.failed = true;
        return 0;
    }
    return plan.base + PAGE * plan.pages++;
}

void pro112_usb_drop(uint64_t address, uint64_t count) {
    if (!plan.base) {
        plan.ordinary = true;
        pmm_free_frame_range(address, count);
        return;
    }
    /* No release path while the logger is live, even on refusal. */
    plan.failed = true;
}

static bool retained(uint64_t address, uint64_t count) {
    if (count != 1 || address < plan.base || (address & (PAGE-1)) ||
        address - plan.base >= plan.pages*PAGE || plan.visited >= plan.pages) return false;
    unsigned index = (address - plan.base)/PAGE;
    if (plan.seen[index] || (plan.next && plan.order[plan.visited] != index)) return false;
    plan.order[plan.visited++] = index;
    plan.seen[index] = true;
    return true;
}

static unsigned construct(uint64_t *arena) {
    const struct vtd_requester usb = {.source=RID, .domain=1};
    const struct vtd_range span = {.source=RID, .mapping={
        .physical=plan.base, .iova=plan.base, .bytes=plan.pages*PAGE, .direction=DMA_BIDIRECTIONAL}};
    const struct vtd_layout layout = {
        .arena=arena, .physical=MODEL_BASE, .pages=TABLES, .physical_bits=39,
        .devices=&usb, .device_count=1, .ranges=&span, .range_count=1
    };
#ifdef SRVROS_PRO112_USBIDLE
    if (arena!=image) return vtd_legacy_revoked(&layout,RID);
#endif
    return vtd_legacy_build(&layout);
}

/* Derive the expected tree from the interval, visiting sibling slots
 * even outside the span. Never follow links in the image. First-use
 * order for one ascending interval is depth first. */
static bool exact_level(unsigned *used, unsigned shift, uint64_t start) {
    if (*used >= plan.tables) return false;
    const uint64_t *table = image + WORDS * (*used)++;
    uint64_t size = 1ull << shift;
    for (unsigned i=0; i<WORDS; i++) {
        uint64_t address = start + i*size;
        uint64_t expected = 0;
        if (address < plan.base + plan.pages*PAGE && address + size > plan.base) {
            if (shift == 12) expected = address | 3;
            else {
                expected = (MODEL_BASE + *used*PAGE) | 3;
                if (!exact_level(used, shift-9, address)) return false;
            }
        }
        if (table[i] != expected) return false;
    }
    return true;
}

static bool exact_image(void) {
    if (plan.tables < 9 || plan.tables > TABLES) return false;
    for (unsigned p=0; p<5; p++) {
        for (unsigned i=0; i<WORDS; i++) {
            uint64_t expected = 0;
            if (p == 0 && i == 0) expected = (MODEL_BASE + 4*PAGE) | 1;
            if (p == 4 && i == 2*RID) expected = (MODEL_BASE + 5*PAGE) | 1;
            if (p == 4 && i == 2*RID+1) expected = 0x102;
            if (image[p*WORDS+i] != expected) return false;
        }
    }
    unsigned used = 5;
    if (!exact_level(&used, 39, 0) || used != plan.tables) return false;
    for (unsigned i=used*WORDS; i<TABLES*WORDS; i++)
        if (image[i]) return false;
    return true;
}

#ifdef SRVROS_PRO112_USBIDLE
/* Reconstruct the expected revoked view in separate never-published
 * scratch space. Only the root link to the empty bus page survives. */
bool pro112_usb_revocation_model(void) {
    static uint64_t revoked[TABLES*WORDS] __attribute__((aligned(4096)));
    static bool attempted;
    if (attempted || plan.failed || plan.next!=1 || plan.pages!=PRO112_PAGES || !exact_image()) return false;
    attempted=true;
    if (construct(revoked)!=plan.tables || revoked[0]!=((MODEL_BASE+4*PAGE)|1)) return false;
    for (unsigned i=1;i<TABLES*WORDS;i++) if (revoked[i]) return false;
    return exact_image() && pmm_frames_have_tag(plan.base,CAPACITY,PMM_FRAME_DMA_PINNED);
}
#endif

void pro112_usb_check(unsigned phase) {
    plan.visited = 0;
    for (unsigned i=0; i<CAPACITY; i++) plan.seen[i] = false;
    /* 21 controller pages and at least seven for the storage device. */
    bool ok = !plan.failed && plan.base && phase == plan.next && phase < 2 &&
        plan.pages >= 28 && plan.pages <= CAPACITY &&
        pmm_frames_have_tag(plan.base, CAPACITY, PMM_FRAME_DMA_PINNED) &&
        pro112_usb_retained(retained) && plan.visited == plan.pages;
    if (ok && !phase) plan.tables = construct(image);
#ifdef SRVROS_PRO112_USBSPAN
    ok = ok && plan.pages == PRO112_PAGES && pro112_usb_submissions(phase);
#endif
    if (!ok || plan.failed || !exact_image()) {
        plan.failed = true;
        console_printf("pro112-usbplan: refused phase=%u pages=%u visited=%u tables=%u\n",
                       (uint64_t)phase, (uint64_t)plan.pages, (uint64_t)plan.visited, (uint64_t)plan.tables);
        return;
    }
    plan.next++;
    console_printf("pro112-usbplan: phase=%u rid=160 pinned=128 pages=%u retained=%u tables=%u levels=4 irq=0 published=0 grant=0\n",
                   (uint64_t)phase, (uint64_t)plan.pages, (uint64_t)plan.visited, (uint64_t)plan.tables);
}

#ifdef SRVROS_PRO112_USBSTOP
#include "pro112_usb_stop.h"
bool pro112_stop_pool(void) {
    return !plan.failed && plan.next==2 && plan.visited==PRO112_PAGES && plan.pages==PRO112_PAGES &&
        pmm_frames_have_tag(plan.base,CAPACITY,PMM_FRAME_DMA_PINNED) && exact_image();
}
#endif
