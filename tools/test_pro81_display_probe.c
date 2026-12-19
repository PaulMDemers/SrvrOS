#include <assert.h>
#include <stdarg.h>
#include <limine.h>
#include <stdio.h>
#include <string.h>
#include <srvros/console.h>
#include <srvros/display_profile.h>
#include <srvros/backlight.h>
#include <srvros/pro81_display_probe.h>
#include <srvros/timer.h>
#include <srvros/vmm.h>
#include "../kernel/src/intel_boot_claim.c"

enum { MMIO = 0xa0000000u, GTT = 0x200000, FENCE = 0x100000, FRAME = 0x70040 };
static const struct pci_device gpu = {.device = 2, .class_code = 3, .revision = 9,
    .vendor_id = 0x8086, .device_id = 0x0126};
static const struct pci_device pch = {.device = 31};
static struct limine_framebuffer fb = {.address = (void *)(uintptr_t)0x10000000,
    .width = 1280, .height = 800, .bpp = 32, .pitch = 5120, .memory_model = LIMINE_FRAMEBUFFER_RGB,
    .red_mask_size = 8, .green_mask_size = 8, .blue_mask_size = 8, .red_mask_shift = 16, .green_mask_shift = 8};
static struct limine_memmap_entry region = {.base = MMIO, .length = 0x400000, .type = LIMINE_MEMMAP_RESERVED};
static struct limine_memmap_entry *entries[] = {&region};
static struct limine_memmap_response map = {.entry_count = 1, .entries = entries};

#ifdef SRVROS_PRO81_PRIVATE
#include <srvros/pmm.h>
#include <srvros/display_access.h>
#include <srvros/scanout_space.h>
#include <sys/wait.h>
#include <sys/mman.h>
#include <unistd.h>
static const struct pci_device bridge;
static struct limine_memmap_entry usable = {.base=0x10000000, .length=0x4000000, .type=LIMINE_MEMMAP_USABLE};
enum { TEST_LIMIT = 0x400000, SURF=0x7019c, LIVE=0x701ac, FLIPS=0x70044, SLOT=0x14000000, PTE=GTT+SLOT/1024 };
enum fault {GOOD, PLATFORM, DMA, NO_ALIAS, ALLOCATION, LEASE, BUSY, DIRTY, DUPLICATE, CHANGED,
            CURSOR, WAKE, ENGINE, LOST, STUCK, CORRUPT, NO_RESTORE, FOREIGN_FLIP, FAILED_CLEAR, WAKE_STUCK,
            RETIRE, MAP, FILLED, MIRROR, GAPS, SURVEY_DRIFT, SHORT_TABLE, ACK_BUSY, ACK_LOST, RING_DRIFT, NONEMPTY,
            TABLE_AFTER, TABLE_DURING, WRONG_TAIL, THREAD_ASLEEP, BUSY_PARSER, ACTIVE_BATCH,
            PENDING_HEAD, FLUSH, BAD_PAGES, BAD_FIFO, FIFO_ERROR, BAD_OFFSET, BAD_START, LOST_STORE,
            POST_HEAD, POST_ACK, POST_TABLE, POST_PARSER, LATE_BATCH, FOREIGN_COMMAND, FOREIGN_PANEL, BAD_REHEARSAL,
            LATE_RING, LATE_ALIAS, FINAL_CLEAR, NO_FLIP_COUNT, SURFACE_LOST, LIVE_ACK_LOST,
            SWIZZLED, SWIZZLE_DRIFT, BAD_SECOND, REOPEN_FAIL, FRONT_ALIAS, LIVE_ROOT, LIVE_MMIO, ROOT_LEAK, CLIENT_ABORT, POST_LATCH,
            PF_RESERVED, PF_ENABLED, PF_FILTER, OTHER_BIT29,
            S3_WAKE, S3_ABORT, S3_REMAP, S3_CHANGED, S3_RING, S3_PANEL, S3_UNMAP, S3_CLOCK,
            S3_RELEASE_STUCK, S3_RELEASE_FORCE, S3_RELEASE_HIGH, S3_RELEASE_ACK};
static enum fault scenario;
#if SRVROS_PRO81_PRIVATE == 7
static unsigned faults, mismatch_reads;
#endif
static unsigned survey_rows, periods, private_reads;
#if SRVROS_PRO81_PRIVATE >= 3
static unsigned ring_reads;
#endif
static uint64_t survey[4][8], summary[4];
static unsigned allocated, freed, arms, writes, bound, cleared, polls, invalidations;
static _Alignas(4096) uint32_t backing[2][1152*1024];
static bool writable[TEST_LIMIT / 4096];
#else
enum { TEST_LIMIT = GTT + 4096 };
#endif
static uint32_t regs[TEST_LIMIT / 4];
static uint64_t aliases[TEST_LIMIT / 4096];
static unsigned maps, unmaps, reads, translations, fences, fail_map, fail_unmap, delta, change;
static bool mid_capture, slow_clock;
static uint32_t fitter_toggle;
static bool board, bad_pch, bar_changed, bad_fb, timer_ok, wrong_root;
static const char *status;

bool display_profile_is_pro81_board(void) { return board; }
const struct pci_device *pci_find_by_class(uint8_t c, uint8_t sub) {
    if (c == 3 && sub == 0) return &gpu;
#ifdef SRVROS_PRO81_PRIVATE
    if (c == 6 && !sub) return &bridge;
#endif
    assert(c == 6 && sub == 1);
    return &pch;
}
uint32_t pci_read_config32(const struct pci_device *p, uint8_t offset) {
#ifdef SRVROS_PRO81_PRIVATE
    if (p == &bridge) {
        assert(!offset || offset == 0xe4);
        return !offset ? 0x01048086 : scenario == DMA ? 0 : 0xc280619e;
    }
#endif
    if (p == &pch) { assert(!offset); return bad_pch ? 0 : 0x1c498086; }
    assert(p == &gpu);
    switch (offset) {
    case 0: return 0x01268086;
    case 8: return 0x03000009;
    case 0x2c: return 0x00db106b;
    case 0x10: return bar_changed ? 0 : MMIO | 4;
    case 0x18: return 0x9000000c;
    default: assert(offset == 0x14 || offset == 0x1c); return 0;
    }
}
uint16_t pci_read_config16(const struct pci_device *p, uint8_t offset) {
#ifdef SRVROS_PRO81_PRIVATE
    if (p == &gpu && offset == 0x50) return scenario == SHORT_TABLE ? 0x100 : 0x200;
#endif
    assert(p == &gpu && offset == 4);
    return 7;
}

uint64_t vmm_kernel_address_space(void) { return 4096; }
static bool user_roots;
bool vmm_diagnostic_sole_kernel_root(uint64_t root) { return root == 4096 && !wrong_root && !user_roots; }
bool vmm_map_page_in_space(uint64_t root, uint64_t va, uint64_t pa, uint64_t flags) {
    assert(root == 4096 && !(pa % 4096) && pa >= MMIO && pa < MMIO + TEST_LIMIT);
#ifdef SRVROS_PRO81_PRIVATE
    writable[(pa - MMIO)/4096] = flags & VMM_PAGE_WRITABLE;
#if SRVROS_PRO81_PRIVATE == 3
    assert(!(flags & VMM_PAGE_WRITABLE) || pa == MMIO + 0xa000);
#elif SRVROS_PRO81_PRIVATE == 4
    assert(!(flags & VMM_PAGE_WRITABLE) || pa == MMIO + 0xa000 || pa == MMIO + 0x22000);
#elif SRVROS_PRO81_PRIVATE >= 5
    unsigned offset = pa - MMIO;
    assert(!(flags & VMM_PAGE_WRITABLE) || offset == 0xa000 || offset == 0x22000 ||
        #ifdef SRVROS_PRO81_NORMAL
        offset == 0x48000 ||
#endif
        offset == 0x70000 || offset == 0x101000 || offset == PTE || offset == PTE + 4096 ||
        (SRVROS_PRO81_PRIVATE >= 6 && (offset == PTE + 8192 || offset == PTE + 12288)));
#endif
    flags &= ~VMM_PAGE_WRITABLE;
#endif
    assert(flags == (VMM_PAGE_NO_EXECUTE | VMM_PAGE_CACHE_DISABLE | VMM_PAGE_WRITE_THROUGH));
    unsigned slot = (pa - MMIO) / 4096;
    assert(!aliases[slot] && va);
    if (maps + 1 == fail_map) return false;
    maps++;
    aliases[slot] = va;
    return true;
}
bool vmm_virt_to_phys_in_space(uint64_t root, uint64_t va, uint64_t *pa) {
    assert(root == 4096);
    if (va >= (uintptr_t)fb.address && va < (uintptr_t)fb.address + 4096000) {
        *pa = va - (uintptr_t)fb.address + 0x90000000;
        if (bad_fb && *pa == 0x90100000) *pa += 4096;
        return true;
    }
    for (unsigned i = 0; i < TEST_LIMIT / 4096; i++)
        if (aliases[i] == va) { *pa = MMIO + i * 4096; return true; }
    return false;
}
bool vmm_unmap_page_in_space(uint64_t root, uint64_t va, uint64_t *pa) {
    assert(vmm_virt_to_phys_in_space(root, va, pa));
    if (++unmaps == fail_unmap) return false;
    aliases[(*pa - MMIO) / 4096] = 0;
    return true;
}
uint32_t pro81_probe_read(uint32_t reg) {
    assert(reg % 4 == 0 && reg < sizeof regs && aliases[reg / 4096]);
#ifdef SRVROS_PRO81_PRIVATE
    assert(intel_boot_check(INTEL_BOOT_PRO81, &gpu));
    if (maps > 15) {
#if SRVROS_PRO81_PRIVATE == 7
        /* Replay 891ac603493a6c5c at its exact flip number. Change just one
         * live sample and distinguish other bits and registers. */
        if (arms == 270 && regs[LIVE/4] == regs[SURF/4]) {
            if (reg == 0x68080 && (scenario == PF_RESERVED || scenario == PF_ENABLED ||
                scenario == PF_FILTER) && !mismatch_reads++) {
                if (scenario == PF_ENABLED) return 0xa0000000;
                if (scenario == PF_FILTER) return 0x20800000;
                return 0x20000000;
            }
            if (reg == 0x71008 && scenario == OTHER_BIT29 && !mismatch_reads++) return 0x20000000;
        }
        /* A single bad route sample after a live flip, never retried. */
        if (scenario == POST_LATCH && arms == 1456 && regs[LIVE/4] == regs[SURF/4] &&
            reg == 0x45000 && !mismatch_reads++) return 8192;
#endif
        if (reg >= GTT && ++private_reads == 2 * 524288 && scenario == SURVEY_DRIFT) return 3;
#if SRVROS_PRO81_PRIVATE >= 3
        if (reg == 0x22140 && scenario == LATE_BATCH && ring_reads >= 36) return 1;
        if (reg == GTT + 0x2000 && ((scenario == TABLE_DURING && writes == 1) ||
                                    (scenario == TABLE_AFTER && writes == 2))) return 3;
        if (reg == 0x130090 && scenario == ACK_LOST && ring_reads == 4) return 0;
        if (reg == 0x13805c && scenario == THREAD_ASLEEP) return 1;
        if ((reg & 0xffff) >= 0x2030 && (reg & 0xffff) <= 0x203c && reg < 0x30000) {
            assert((writes == 1 || (SRVROS_PRO81_PRIVATE == 4 && writes == 2) || (SRVROS_PRO81_PRIVATE >= 5 && writes >= 2)) && regs[0x130090/4] == 1);
            ring_reads++;
            if (scenario == RING_DRIFT && reg == 0x22038 && ring_reads > 12) return 4096;
        }
#endif
        if (scenario == CHANGED && reg == GTT + 0x2000 && backing[0][0]) return 3;
        return regs[reg / 4];
    }
#else
    assert(intel_boot_check(INTEL_BOOT_OBSERVER, &gpu));
#endif
    reads++;
    if (reg == 0x68080 && translations && fitter_toggle) return fitter_toggle;
    if (mid_capture && reg == 0x701ac && translations) return 4096;
    if (reg >= GTT) { assert(reg < GTT + 4000); translations++; }
    if (reg >= FENCE && reg < GTT) { assert(reg < FENCE + 128); fences++; }
    return regs[reg / 4];
}
static uint64_t clock_us;
uint64_t timer_monotonic_us(void) { return clock_us; }
bool timer_delay_us(uint64_t us) {
    clock_us += slow_clock ? 50001 : us;
#ifdef SRVROS_PRO81_PRIVATE
    if (us == 100) {
        if (scenario == LIVE_ACK_LOST && polls == 300) regs[0x130090/4] = 0;
        if (scenario == CORRUPT) regs[GTT/4 + 999] = 0;
        if (++polls % 150 == 0) {
            regs[FRAME/4]++;
#if SRVROS_PRO81_PRIVATE >= 6
            if (scenario != STUCK && !(scenario == NO_RESTORE && arms == 161)) {
                uint32_t old = regs[LIVE/4];
                regs[LIVE/4] = regs[SURF/4];
                if (old && old != regs[LIVE/4])
                    assert(!mprotect(backing[old != SLOT], sizeof backing[0], PROT_READ|PROT_WRITE));
            }
#else
            if (scenario != STUCK && !(scenario == NO_RESTORE && arms == 2))
                regs[LIVE/4] = regs[SURF/4];
#endif
        }
        return true;
    }
#endif
#ifdef SRVROS_PRO81_NORMAL
    if (user_roots && us == 20000) {
        if (scenario != S3_CLOCK) regs[FRAME/4]++;
        return true;
    }
#endif
    assert(us == 20000 && translations == 1000 && fences == 32);
    regs[FRAME / 4] += delta;
    if (change == 1) bar_changed = true;
    else if (change) regs[change / 4] ^= 0x1000;
    return timer_ok;
}
void console_printf(const char *format, ...) {
#if SRVROS_PRO81_PRIVATE == 7
    if (scenario >= S3_RELEASE_STUCK && arms == 6 && strstr(format, "pro81-power: release ")) {
        va_list args;
        va_start(args, format);
        bool stuck = scenario == S3_RELEASE_STUCK;
        bool force = scenario == S3_RELEASE_FORCE || scenario == S3_RELEASE_HIGH;
        uint32_t observed = scenario == S3_RELEASE_HIGH ? 0x10000 : scenario == S3_RELEASE_ACK ? 2 : 1;
        assert(va_arg(args, uint64_t) == 1 && va_arg(args, uint64_t) == 0);
        assert(!strcmp(va_arg(args, const char *), stuck ? "release-poll" : "release-readback"));
        assert(va_arg(args, uint64_t) == 1);
        assert(va_arg(args, uint64_t) == (stuck ? 50000 : 1));
        assert(va_arg(args, uint64_t) == (scenario == S3_RELEASE_ACK ? 2u : (unsigned)stuck));
        assert(va_arg(args, uint64_t) == (force ? 0xa18c : 0x130090));
        assert(va_arg(args, uint64_t) == (stuck ? 1 : UINT32_MAX));
        assert(va_arg(args, uint64_t) == 0);
        assert(va_arg(args, uint64_t) == observed);
        va_end(args);
        faults++;
    }
    if (scenario == PF_RESERVED && strstr(format, "pro81-fitter:")) {
        va_list args;
        va_start(args, format);
        assert(va_arg(args, uint64_t) == 1);
        va_end(args);
    }
    if (scenario == POST_LATCH && strstr(format, "pro81-fault:")) {
        va_list args;
        va_start(args, format);
        if (!faults++) {
            assert(!strcmp(va_arg(args, const char *), "latched-route"));
            assert(va_arg(args, uint64_t) == 1455);
        } else {
            assert(va_arg(args, uint64_t) == 0x45000 && va_arg(args, uint64_t) == UINT32_MAX);
            assert(va_arg(args, uint64_t) == 0 && va_arg(args, uint64_t) == 8192);
        }
        va_end(args);
    }
#endif
#if SRVROS_PRO81_PRIVATE == 6
    if (strstr(format, "pro81-motion: session=")) {
        va_list args;
        va_start(args, format);
        uint64_t pass = va_arg(args, uint64_t);
        assert(pass == arms/161 && va_arg(args, uint64_t) == 160);
        assert(va_arg(args, uint64_t) == 19600);
        uint32_t first = va_arg(args, uint64_t);
        uint32_t last = va_arg(args, uint64_t);
        assert(last-first == 159 && va_arg(args, uint64_t) == 159*15000);
        assert(!va_arg(args, uint64_t) && va_arg(args, uint64_t) == 1);
        assert((uint32_t)va_arg(args, uint64_t)-last == 1);
        assert(va_arg(args, uint64_t) == regs[FLIPS/4]);
        va_end(args);
    }
#endif
#ifdef SRVROS_PRO81_PRIVATE
    if (strstr(format, "pro81-ggtt: start=") || strstr(format, "pro81-ggtt: stable_entries=")) {
        va_list args;
        va_start(args, format);
        if (strstr(format, "stable_entries=")) {
            assert(!periods++);
            for (unsigned i = 0; i < 4; i++) summary[i] = va_arg(args, uint64_t);
        } else {
            assert(survey_rows < 4);
            for (unsigned i = 0; i < 8; i++) survey[survey_rows][i] = va_arg(args, uint64_t);
            survey_rows++;
        }
        va_end(args);
    }
#endif
    if (!strncmp(format, "pro81-display: status=", 22)) {
        va_list args;
        va_start(args, format);
        status = va_arg(args, const char *);
        va_end(args);
    }
}

static void reset(void) {
    memset(&intel_boot_state, 0, sizeof intel_boot_state);
#ifdef SRVROS_PRO81_PRIVATE
    assert(intel_boot_select(INTEL_BOOT_PRO81));
#else
    assert(intel_boot_select(INTEL_BOOT_OBSERVER));
#endif
    maps = unmaps = reads = translations = fences = fail_map = fail_unmap = change = 0;
    board = timer_ok = true;
    fitter_toggle = 0;
    slow_clock = mid_capture = false;
    bad_pch = bar_changed = bad_fb = wrong_root = false;
    status = NULL;
    delta = 1;
    memset(regs, 0, sizeof regs);
    memset(aliases, 0, sizeof aliases);
    /* Native mode and fence values from 06027cc41cfcfdbb. Interior PTEs and
     * advancing frame counter are simulated, not a native flip receipt. */
    regs[0x41000 / 4] = 0x80000000;
    regs[0x70008 / 4] = 0xc0000050;
    regs[0x6001c / 4] = (1279u << 16) | 799;
    regs[0x70180 / 4] = 0x98004400;
    regs[0x70188 / 4] = 5120;
    regs[0x60100 / 4] = 0xbe044000;
    regs[0xf000c / 4] = 0x80022350;
    regs[0xf0008 / 4] = 0xc0000000;
    regs[0xe1180 / 4] = 0x80300302;
    regs[FENCE / 4] = 1;
    regs[FENCE / 4 + 1] = 0x00fff027;
    regs[FENCE / 4 + 2] = 0x01000001;
    regs[FENCE / 4 + 3] = 0x01fff027;
    for (unsigned i = 0; i < 1000; i++) regs[GTT / 4 + i] = 0x8ba00003 + 4096 * i;
}
#ifdef SRVROS_PRO81_PRIVATE
#include "test_pro81_private.inc"
#else
static void expect(enum pro81_display_result result, const char *reason) {
    assert(pro81_display_probe(&fb, &map) == result);
    assert(status && !strcmp(reason, status));
    assert(maps == unmaps);
    if (result != PRO81_MAPPING_FAULT)
        for (unsigned i = 0; i < TEST_LIMIT / 4096; i++) assert(!aliases[i]);
}
int main(void) {
    reset(); expect(PRO81_CAPTURED, "stable");
    assert(maps == 15 && translations == 2000 && fences == 64);
    unsigned observed = reads;
    expect(PRO81_REFUSED, "boot-client"); /* No second boot client. */
    assert(reads == observed);
    reset(); regs[FRAME / 4] = UINT32_MAX; expect(PRO81_CAPTURED, "stable");
    reset(); regs[FENCE / 4 + 2] = 0; regs[FENCE / 4 + 3] = 0;
    expect(PRO81_CAPTURED, "stable"); /* Disjoint fence absent throughout. */
    reset(); board = false; expect(PRO81_REFUSED, "platform"); assert(!maps);
    reset(); wrong_root = true; expect(PRO81_REFUSED, "kernel-root"); assert(!maps);
    reset(); bad_pch = true; expect(PRO81_REFUSED, "resources"); assert(!maps);
    reset(); region.type = LIMINE_MEMMAP_USABLE; expect(PRO81_REFUSED, "resources"); assert(!maps);
    region.type = LIMINE_MEMMAP_RESERVED;
    reset(); fb.pitch += 512; expect(PRO81_REFUSED, "framebuffer"); assert(!maps); fb.pitch -= 512;
    reset(); bad_fb = true; expect(PRO81_REFUSED, "framebuffer"); assert(!maps);
    for (unsigned i = 1; i <= 15; i++) {
        reset(); fail_map = i; expect(PRO81_REFUSED, "mapping"); assert(!reads && maps == i - 1);
        reset(); fail_unmap = i; expect(PRO81_MAPPING_FAULT, "retirement-fault");
    }
    reset(); slow_clock = true; expect(PRO81_REFUSED, "timer");
    reset(); mid_capture = true; expect(PRO81_REFUSED, "unstable-route");
    reset(); timer_ok = false; expect(PRO81_REFUSED, "timer");
    reset(); delta = 0; expect(PRO81_REFUSED, "frame-counter");
    reset(); delta = 4; expect(PRO81_REFUSED, "frame-counter");
    reset(); change = 1; expect(PRO81_REFUSED, "identity"); assert(translations == 1000);
    reset(); change = 0x701ac; expect(PRO81_REFUSED, "route");
    reset(); change = 0x7019c; expect(PRO81_REFUSED, "route");
    reset(); fitter_toggle = 1u << 29; expect(PRO81_CAPTURED, "stable");
    reset(); fitter_toggle = 1u << 31; expect(PRO81_REFUSED, "unstable-route");
    reset(); fitter_toggle = 1u << 23; expect(PRO81_REFUSED, "unstable-route");
    reset(); change = 0x60100; expect(PRO81_REFUSED, "changed-route");
    reset(); regs[0x71008 / 4] = 0x80000000; expect(PRO81_REFUSED, "route");
    reset(); change = FENCE + 8; expect(PRO81_REFUSED, "fence");
    reset(); change = FENCE + 120; expect(PRO81_REFUSED, "fence");
    reset(); regs[GTT / 4 + 50] = 0; expect(PRO81_REFUSED, "ggtt");
    reset(); change = GTT + 4 * 499; expect(PRO81_REFUSED, "ggtt");
    puts("pro81-display: PASS observer identity, two snapshots, frame wrap, drift, refusal and mapping retirement");
}
#endif
