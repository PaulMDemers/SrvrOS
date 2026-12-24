/* Real private allocator and VT-d builder with simulated PMM and retained fields. */
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "../kernel/diagnostics/pro112_usb_plan.c"

static uint64_t base, fields[CAPACITY];
static unsigned count, frees, ordinary;
static bool tagged, logger, fixture;

uint64_t pmm_alloc_frames_tagged(uint64_t n, enum pmm_frame_tag tag) {
    if (tag == PMM_FRAME_DMA) {
        ordinary++;
        return 0x123000;
    }
    assert(tag == PMM_FRAME_DMA_PINNED && n == CAPACITY);
    return base;
}
bool pmm_frames_have_tag(uint64_t addr, uint64_t n, enum pmm_frame_tag tag) {
    return tagged && addr == base && n == CAPACITY && tag == PMM_FRAME_DMA_PINNED;
}
void pmm_free_frame_range(uint64_t addr, uint64_t n) {
    assert(addr == 0x123000 && n == 1);
    frees++;
}
bool pro112_usb_retained(bool (*visit)(uint64_t, uint64_t)) {
    for (unsigned i=0; i<count; i++)
        if (!visit(fields[i], 1)) return false;
    return logger;
}
void console_printf(const char *fmt, ...) {
    if (!fixture) return;
    va_list ap;
    va_start(ap, fmt);
    for (; *fmt; ++fmt) {
        if (*fmt != '%') putchar(*fmt);
        else {
            ++fmt;
            assert(*fmt == 'u');
            printf("%llu", (unsigned long long)va_arg(ap, uint64_t));
        }
    }
    va_end(ap);
}
static void reset(uint64_t start) {
    memset(&plan, 0, sizeof plan);
    base = start;
    tagged = logger = true;
    ordinary = frees = count = 0;
}
static void setup(uint64_t start, unsigned pages) {
    reset(start);
    pro112_usb_begin();
    for (unsigned i=0; i<pages; ++i) {
        fields[i] = pro112_usb_pages(1);
        assert(fields[i] == base + i*PAGE);
    }
    count = pages;
    assert(!ordinary && !frees);
}
static void success(uint64_t start, unsigned pages, unsigned tables) {
    setup(start, pages);
    pro112_usb_check(0);
    assert(!plan.failed && plan.tables == tables && plan.next == 1);
    pro112_usb_check(1);
    assert(!plan.failed && plan.next == 2 && !ordinary && !frees);
}
int main(int argc, char **argv) {
    fixture = argc == 2 && !strcmp(argv[1],"--fixture");
    success(0x650000, 66, 9);
    if (fixture) return 0;
    success(0x1ff000, 28, 10);
    success(0x3ffff000, 128, 11);
    success(0xfff80000, 128, 9);
    /* Flip every word, including the blank context for all other sources,
     * empty interrupt and queue pages, padding and the unused pool tail. */
    for (unsigned i=0; i<TABLES*WORDS; i++) {
        image[i] ^= 1;
        assert(!exact_image());
        image[i] ^= 1;
    }
    reset(0x600000);
    pro112_usb_drop(pro112_usb_pages(1), 1);
    assert(frees == 1 && ordinary == 1);
    pro112_usb_begin();
    assert(plan.failed && !plan.base);
    uint64_t invalid[] = {0,1,0xfff81000,1ull<<32};
    for (unsigned i=0; i<sizeof invalid/sizeof invalid[0]; i++) {
        reset(invalid[i]);
        pro112_usb_begin();
        assert(plan.failed && pro112_usb_pages(1) == 0x123000 && ordinary == 1);
    }
    for (unsigned fault=0; fault<15; fault++) {
        setup(0x600000, 64);
        pro112_usb_check(0);
        assert(plan.next == 1);
        switch (fault) {
        case 0: fields[30] = fields[3]; break;
        case 1: fields[1]++; break;
        case 2: fields[3] = base-PAGE; break;
        case 3: fields[22] = base+count*PAGE; break;
        case 4: count--; break;
        case 5: tagged = false; break;
        case 6: logger = false; break;
        case 7: fields[2] = fields[1]; fields[1] = base+2*PAGE; break;
        case 8: pro112_usb_drop(base,1); break;
        case 9: assert(!pro112_usb_pages(1)); break;
        case 10: pro112_usb_begin(); break;
        case 11: pro112_usb_check(0); break;
        case 12: image[WORDS] = 1; break;
        case 13: image[4*WORDS+2*RID] = 0; break;
        case 14: image[8*WORDS+64] = (base+64*PAGE)|3; break;
        }
        pro112_usb_check(1);
        assert(plan.failed && plan.next == 1 && !ordinary && !frees);
    }
    setup(0x600000, 128);
    assert(!pro112_usb_pages(1) && plan.failed);
    setup(0x600000, 28);
    assert(!pro112_usb_pages(2) && plan.failed);
    setup(0x600000, 27);
    pro112_usb_check(0);
    assert(plan.failed);
    setup(0x600000, 28);
    pro112_usb_check(1);
    assert(plan.failed);
    puts("Pro11,2 USB allocation, retention and unpublished map checks passed");
}
