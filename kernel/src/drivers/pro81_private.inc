/* Shared Pro boot admission. Single boot CPU, before
 * APs or other display owners. Only the desktop profile admits userspace
 * between setup and final validation. All published backing and both
 * graphics reservations live through reset, even on successful handback. */
#include <srvros/display_access.h>
#include <srvros/display_present.h>
#include <srvros/pmm.h>
#include <srvros/scanout_space.h>
#include <srvros/x86_cache.h>
#include "intel_alias_ram.inc"

enum {
    SLOT_PAGES = 1152, SLOT_BYTES = SLOT_PAGES * 4096,
    SLOT_COUNT = SRVROS_PRO81_PRIVATE >= 6 ? 2 : 1,
    BIND_PAGES = SLOT_COUNT * SLOT_PAGES,
    FIRST = 0x14000000, SECOND = 0x14800000,
    BAR_BYTES = 0x10000000, BOOT_FENCE = 0x01000000,
    FLIPS = 0x70044, FORCE = 0xa18c, ACK = 0x130090,
    INVALIDATE = 0x101008, FIRST_PTE = GGTT_OFFSET + FIRST / 1024
};
static const struct scanout_space_range slots[] = {
    {FIRST / 4096, SLOT_PAGES}, {SECOND / 4096, SLOT_PAGES}
};
static const uint32_t extra[] = {
    0x43000, 0x72000, 0x73000, 0xa000, 0x130000,
#if SRVROS_PRO81_PRIVATE >= 2
    0x2000, 0x12000, 0x22000, 0x138000,
#endif
#if SRVROS_PRO81_PRIVATE == 2 || SRVROS_PRO81_PRIVATE >= 5
    0x101000,
#endif
#if SRVROS_PRO81_PRIVATE >= 4
    0x120000,
#if SRVROS_PRO81_PRIVATE >= 6
    0x45000, /* Inherited display tile swizzle. Read only. */
#endif
#endif
};
static struct {
    struct display_access_token display;
    struct scanout_interval inherited, ranges[2];
    struct vmm_alias_span buffers[2];
    struct intel_alias_ram_catalog ram;
    const struct pci_device *gpu, *pch, *bridge;
    struct limine_framebuffer *fb;
    uint64_t root, gate, serial[2];
    uint32_t table_bytes, cap, flips, mapped, written, arms, latched, occupied;
    uint32_t offsets[COUNT(pages) + COUNT(extra) + 512 + 2];
    uint32_t snapshot[0x200000 / 4];
    bool published, awake, conflict;
#if SRVROS_PRO81_PRIVATE == 7
    bool runtime, incomplete;
    const char *phase;
    uint32_t fitter_high;
    uint32_t bad_reg, expected, observed, mask, arm_frame, poll_frame, poll_live, poll_delta;
    void (*checkpoint)(void *);
    void *checkpoint_arg;
#endif
#if SRVROS_PRO81_PRIVATE >= 6
    bool registered;
#ifdef SRVROS_PRO81_NORMAL
    bool reset_rings;
#endif
    uint32_t arb, latch;
#endif
} trial;
#define RD pro81_probe_read

#ifdef SRVROS_PRO81_DISPLAY_HOST_TEST
extern bool pro81_test_memory(bool buffers);
#define memory_ok pro81_test_memory
#else
#include "intel_cache_cpu.inc"
static uint64_t trial_clock(void *ctx) { (void)ctx; return timer_monotonic_us(); }

static bool memory_ok(bool buffers) {
    const struct x86_cache_io io = {NULL, read_cpu, read_msr, trial_clock};
    struct x86_cache_snapshot cache;
    struct vmm_alias_inventory inventory;
    const struct intel_alias_ram_catalog *ram = &trial.ram;
    uint32_t a, b, c, d;
    cpuid(1, &a, &b, &c, &d);
    unsigned m, p, e, checks;
    if (a != 0x206a7 || !(d & (1u << 19)) || ((b >> 8) & 255) != 8 ||
        !x86_cache_snapshot(&cache, &io) || cache.cpu.physical_bits != 36 ||
        !x86_cache_range(&cache, MMIO, 1024, 3, &m, &p, &e, &checks) || e) {
        console_printf("pro81-private: cache refused signature=%x\n", (uint64_t)a);
        return false;
    }
    if (!buffers) {
        const struct vmm_physical_span bar = {MMIO, 1024};
        struct vmm_unmapped_detail why;
        bool absent = vmm_diagnostic_kernel_physical_unmapped(trial.root, &bar, 1, 36,
            ram->ranges, ram->count, &inventory, &why);
        if (!absent) console_printf("pro81-private: mmio-alias=%u level=%u\n",
            (uint64_t)why.walk.reason, (uint64_t)why.walk.level);
        return absent;
    }
    for (unsigned i = 0; i < 2; i++) {
        const struct vmm_alias_span *q = &trial.buffers[i];
        struct vmm_alias_observation alias;
#ifdef SRVROS_PRO81_NORMAL
        if (trial.runtime) {
            if (!vmm_kernel_dma_alias(trial.root, q->virtual_base, q->physical, SLOT_PAGES, 36, &alias) ||
                !x86_cache_range(&cache, q->physical, SLOT_PAGES, alias.pat_index,
                    &m, &p, &e, &checks) || m != 6 || p != 6 || e != 6) return false;
            continue;
        }
#endif
        if (!vmm_diagnostic_kernel_alias(trial.root, q->virtual_base, q->physical,
                SLOT_PAGES, 36, &alias, NULL) || alias.user || !alias.writable ||
            !x86_cache_range(&cache, q->physical, SLOT_PAGES, alias.pat_index,
                &m, &p, &e, &checks) || m != 6 || p != 6 || e != 6) return false;
    }
#ifdef SRVROS_PRO81_NORMAL
    /* Boot already proved uniqueness. Both tagged allocations remain
     * reserved for this owner while other address spaces exist. */
    if (trial.runtime) return true;
#endif
    struct vmm_alias_detail why;
    bool unique = vmm_diagnostic_unique_kernel_aliases(trial.root, trial.buffers, 2, 36,
        ram->ranges, ram->count, &inventory, &why);
    if (!unique) trial.conflict = true;
    if (!unique) console_printf("pro81-private: aliases=%u\n", (uint64_t)why.reason);
    return unique;
}
#endif

#ifdef SRVROS_PRO81_NORMAL
static bool pwm_requested;
void pro81_display_request_pwm(uint64_t base) {
    if (!trial.root) pwm_requested = base == MMIO;
}
#endif

static bool writable(uint32_t page) {
#ifdef SRVROS_PRO81_NORMAL
    if (pwm_requested && page == (CPU_PWM_DUTY & ~4095u)) return true;
#endif
#if SRVROS_PRO81_PRIVATE >= 4
    if (page == 0x22000) return true;
#endif
#if SRVROS_PRO81_PRIVATE == 2 || SRVROS_PRO81_PRIVATE >= 5
    if (page == (PLANE_SURF & ~4095u) || page == (INVALIDATE & ~4095u) ||
        (page >= FIRST_PTE && page < FIRST_PTE + 4 * SLOT_PAGES)) return true;
#if SRVROS_PRO81_PRIVATE >= 6
    if (page - (GGTT_OFFSET + SECOND / 1024) < 4 * SLOT_PAGES) return true;
#endif
#endif
    return SRVROS_PRO81_PRIVATE >= 2 && page == (FORCE & ~4095u);
}

static bool root_ok(void) {
#if SRVROS_PRO81_PRIVATE == 7
    if (trial.runtime) return trial.registered && display_access_pinned(&trial.display) &&
        vmm_kernel_root_current(trial.root);
#endif
    return vmm_diagnostic_sole_kernel_root(trial.root);
}

static bool page_ok(uint32_t page) {
#if SRVROS_PRO81_PRIVATE == 7
    if (trial.runtime) return root_ok() && vmm_kernel_mmio_pat3_matches(trial.root,
        window + page, MMIO + page, 36, writable(page));
#endif
    uint64_t pa;
    if (!vmm_virt_to_phys_in_space(trial.root, window + page, &pa) || pa != MMIO + page) return false;
#ifndef SRVROS_PRO81_DISPLAY_HOST_TEST
    struct vmm_alias_observation a;
    if (!vmm_diagnostic_kernel_alias(trial.root, window + page, pa, 1, 36, &a, NULL) ||
        a.leaf_sizes != 1 || !a.no_execute || a.user || a.pat_index != 3 ||
        a.writable != writable(page)) return false;
#endif
    return true;
}

static bool map_registers(void) {
    unsigned n = 0;
    for (unsigned i = 0; i < COUNT(pages); i++) trial.offsets[n++] = pages[i];
    for (unsigned i = 0; i < COUNT(extra); i++) trial.offsets[n++] = extra[i];
    for (unsigned i = 4096; i < trial.table_bytes; i += 4096) trial.offsets[n++] = GGTT_OFFSET + i;
#ifdef SRVROS_PRO81_NORMAL
    if (pwm_requested) {
        trial.offsets[n++] = CPU_PWM_DUTY & ~4095u;
        trial.offsets[n++] = PCH_PWM_CTL & ~4095u;
    }
#endif
    while (trial.mapped < n) {
        uint32_t page = trial.offsets[trial.mapped];
        uint64_t va = window + page, pa;
        if (vmm_virt_to_phys_in_space(trial.root, va, &pa) ||
            !vmm_map_page_in_space(trial.root, va, MMIO + page, VMM_PAGE_NO_EXECUTE |
                VMM_PAGE_CACHE_DISABLE | VMM_PAGE_WRITE_THROUGH |
                (writable(page) ? VMM_PAGE_WRITABLE : 0))) return false;
        trial.mapped++;
        if (!page_ok(page)) return false;
    }
    return true;
}

static bool unmap_registers(void) {
    while (trial.mapped) {
        uint32_t page = trial.offsets[trial.mapped - 1];
        uint64_t va = window + page, pa;
        if (!page_ok(page) || !vmm_unmap_page_in_space(trial.root, va, &pa) ||
            pa != MMIO + page || vmm_virt_to_phys_in_space(trial.root, va, &pa)) return false;
        trial.mapped--;
    }
    return true;
}

static bool identity(void) {
    bool exclusive = display_present_handoff_idle();
#if SRVROS_PRO81_PRIVATE >= 6
    if (trial.registered) exclusive = !exclusive && display_present_available();
#endif
    return display_access_pinned(&trial.display) && exclusive &&
        scanout_boot_gate_held(&trial, trial.gate) && root_ok() &&
        intel_boot_check(INTEL_BOOT_PRO81, trial.gpu) && resources(trial.gpu, trial.pch) &&
        pci_read_config32(trial.bridge, 0) == 0x01048086 &&
        pci_read_config32(trial.bridge, 0xe4) == trial.cap &&
        ((pci_read_config16(trial.gpu, 0x50) >> 8) & 3u) == trial.table_bytes >> 20;
}

static bool held(void) {
    if (!identity()) return false;
    for (unsigned i = 0; i < 2; i++)
        if (!scanout_interval_held(&trial.ranges[i], MMIO, APERTURE, BAR_BYTES, BOOT_FENCE, slots[i]) ||
            trial.ranges[i].serial != trial.serial[i] ||
            !pmm_frames_have_tag(trial.buffers[i].physical, SLOT_PAGES, PMM_FRAME_DMA)) return false;
    return true;
}

/* Preserve the first failed sample. Never retry a failed comparison or
 * read the GPU after losing ownership for the sake of a diagnostic. */
#if SRVROS_PRO81_PRIVATE == 7
#define DESKTOP_PHASE(name) (trial.phase = (name))
#else
#define DESKTOP_PHASE(name) ((void)0)
#endif
static bool sample_matches(uint32_t reg, uint32_t value, uint32_t mask, uint32_t expected) {
    (void)reg;
#if SRVROS_PRO81_PRIVATE == 7
    if (reg == PANEL_FITTER && (value & ~mask)) trial.fitter_high++;
#endif
    if ((value & mask) == expected) return true;
#if SRVROS_PRO81_PRIVATE == 7
    if (trial.runtime && !trial.mask) {
        trial.bad_reg = reg;
        trial.observed = value;
        trial.expected = expected;
        trial.mask = mask;
    }
#endif
    return false;
}

static bool reg_matches(uint32_t reg, uint32_t mask, uint32_t expected) {
    return sample_matches(reg, RD(reg), mask, expected);
}

static bool route(uint32_t surface, uint32_t flips) {
    if (!held() || !reg_matches(FLIPS, UINT32_MAX, flips) || !reg_matches(0x43208, ENABLE, 0) ||
        !reg_matches(0x72180, ENABLE, 0) || !reg_matches(0x73180, ENABLE, 0) ||
        !reg_matches(0x70080, 0x3f, 0) || !reg_matches(0x700c0, 0x3f, 0)) return false;
    for (unsigned i = 0; i < COUNT(controls); i++) {
        uint32_t want = i == M_SURFACE || i == M_LIVE ? surface : samples[1].mode[i];
        if (!reg_matches(controls[i], UINT32_MAX, want)) return false;
    }
    for (unsigned i = 0; i < COUNT(inactive); i++)
        if (!reg_matches(inactive[i], inactive_mask(inactive[i]), samples[1].other[i])) return false;
    for (unsigned i = 0; i < FENCE_COUNT; i++) {
        uint32_t reg = FENCE_OFFSET + 8 * i;
        if (!reg_matches(reg, UINT32_MAX, (uint32_t)samples[1].fences[i]) ||
            !reg_matches(reg + 4, UINT32_MAX, samples[1].fences[i] >> 32)) return false;
    }
#if SRVROS_PRO81_PRIVATE >= 6
    if (!reg_matches(0x45000, UINT32_MAX, trial.arb)) return false;
#endif
    return reg_matches(FLIPS, UINT32_MAX, flips);
}

static uint32_t binding(unsigned i) {
    /* Gen6 valid, uncached. Low physical allocations need no high bits. */
    return (uint32_t)trial.buffers[i / SLOT_PAGES].physical + (i % SLOT_PAGES) * 4096 + 3;
}

#if SRVROS_PRO81_PRIVATE == 7
/* The presentation broker restores the caller's CR3 around each service
 * window. Revalidate the lease and wake before continuing register I/O. */
static bool desktop_checkpoint(void) {
    if (!trial.checkpoint) return true;
    trial.checkpoint(trial.checkpoint_arg);
    if (!identity() || !page_ok(0x130000)) return false;
    uint32_t ack = RD(ACK);
    return ack != UINT32_MAX && (ack & 1);
}
#endif

static bool census(bool initial) {
    uint64_t begin = timer_monotonic_us();
    unsigned occupied = 0, aliases = 0;
    for (unsigned i = 0; i < trial.table_bytes / 4; i++) {
#if SRVROS_PRO81_PRIVATE == 7
        if (trial.runtime && !(i % 1024) &&
            ((!(i % 4096) && !desktop_checkpoint()) || !page_ok(GGTT_OFFSET + 4*i))) return false;
#endif
        uint32_t entry = RD(GGTT_OFFSET + 4 * i);
        if (!initial) {
            unsigned j = i - slots[0].first;
#if SRVROS_PRO81_PRIVATE >= 6
            /* The journal is packed, the two GPU address intervals are not. */
            if (j >= SLOT_PAGES) {
                unsigned second = i - slots[1].first;
                j = second < SLOT_PAGES ? SLOT_PAGES + second : UINT32_MAX;
            }
#endif
            uint32_t want = j < trial.written ? binding(j) : trial.snapshot[i];
            if (entry != want) {
#ifdef SRVROS_PRO81_NORMAL
                console_printf("pro81-display: GGTT mismatch slot=%u expected=%x actual=%x\n",
                    (uint64_t)i, (uint64_t)want, (uint64_t)entry);
#endif
                return false;
            }
        } else {
            if (entry == UINT32_MAX || (i < PAGES && entry != samples[1].entries[i])) return false;
            trial.snapshot[i] = entry;
            uint64_t pa = (entry & 0xfffff000u) | ((uint64_t)(entry & 0xff0) << 28);
            for (unsigned k = 0; k < 2; k++) {
                if ((entry & 1) && pa - trial.buffers[k].physical < SLOT_BYTES) aliases++;
                if (entry && i - slots[k].first < SLOT_PAGES) occupied++;
            }
        }
        if (!(i & 4095) && timer_monotonic_us() - begin > 2000000) return false;
    }
    if (initial) trial.occupied = occupied;
    if (aliases) trial.conflict = true;
    if (initial) console_printf("pro81-private: occupied=%u aliases=%u first=%x second=%x\n",
        (uint64_t)occupied, (uint64_t)aliases, (uint64_t)trial.snapshot[slots[0].first],
        (uint64_t)trial.snapshot[slots[1].first]);
    return !aliases && timer_monotonic_us() - begin <= 2000000;
}

#if SRVROS_PRO81_PRIVATE == 1
/* Evidence only. A zero run, repeated entry or mirrored range never
 * changes the selected slots or supplies a grant to the flip kernel. */
static void describe_span(unsigned first, unsigned end) {
    unsigned zero = 0, invalid = 0, same = 0, longest = 0, run = 0;
    unsigned next = first, candidates[2] = {0}, found = 0;
    for (unsigned i = first; i < end; i++) {
        uint32_t entry = trial.snapshot[i];
        if (entry) {
            if (!(entry & 1)) invalid++;
            if (entry == trial.snapshot[0]) same++;
            run = 0;
            next = (i + 64) & ~63u;
        } else {
            zero++;
            if (++run > longest) longest = run;
            /* Disjoint, 256 KiB aligned runs including the fetch guard. */
            if (found < 2 && i + 1 == next + SLOT_PAGES) {
                candidates[found++] = next;
                next += SLOT_PAGES;
            }
        }
    }
    console_printf("pro81-ggtt: start=%u pages=%u zero=%u invalid_nonzero=%u same_as_page0=%u longest_zero=%u fit0=%u fit1=%u\n",
        (uint64_t)first, (uint64_t)(end - first), (uint64_t)zero, (uint64_t)invalid,
        (uint64_t)same, (uint64_t)longest, (uint64_t)candidates[0], (uint64_t)candidates[1]);
}

static void describe_table(void) {
    unsigned count = trial.table_bytes / 4;
    /* The common interval registry conservatively uses eight bytes per
     * entry. Report the rest separately, never claim it through this API. */
    unsigned limit = trial.table_bytes / 8;
    describe_span(BAR_BYTES / 4096, limit);
    describe_span(limit, count);
    for (unsigned k = 0; k < COUNT(slots); k++)
        describe_span(slots[k].first, slots[k].first + slots[k].pages);
    unsigned period = 1;
    for (; period < count; period *= 2) {
        unsigned i = period;
        while (i < count && trial.snapshot[i] == trial.snapshot[i - period]) i++;
        if (i == count) break;
    }
    /* Length of the constant tail can distinguish a filled table from
     * copies of the visible image, even when both begin with page zero. */
    unsigned tail = count - 1;
    while (tail && trial.snapshot[tail - 1] == trial.snapshot[count - 1]) tail--;
    console_printf("pro81-ggtt: stable_entries=%u period_pages=%u tail_start=%u tail_pte=%x\n",
        (uint64_t)count, (uint64_t)(period < count ? period : 0), (uint64_t)tail,
        (uint64_t)trial.snapshot[count - 1]);
}
#endif

static bool paint(void) {
    /* Constant across every tile, including the guard. No swizzle dependency. */
    for (unsigned i = 0; i < 2; i++) {
        volatile uint32_t *p = (void *)(uintptr_t)trial.buffers[i].virtual_base;
        uint32_t color = i ? 0x00322050 : 0x00096370;
        for (unsigned j = 0; j < SLOT_BYTES / 4; j++) p[j] = color;
        __asm__ volatile("mfence" ::: "memory");
        for (unsigned j = 0; j < SLOT_BYTES / 4; j += 16)
            __asm__ volatile("clflush (%0)" :: "r"(&p[j]) : "memory");
        __asm__ volatile("mfence" ::: "memory");
        for (unsigned j = 0; j < SLOT_BYTES / 4; j++) if (p[j] != color) return false;
    }
    return true;
}

#if SRVROS_PRO81_PRIVATE >= 2
#ifdef SRVROS_PRO81_DISPLAY_HOST_TEST
extern void pro81_test_write(uint32_t reg, uint32_t value);
#define store_reg pro81_test_write
#else
static void store_reg(uint32_t reg, uint32_t value) {
    *(volatile uint32_t *)(uintptr_t)(window + reg) = value;
    __asm__ volatile("mfence" ::: "memory");
}
#endif

/* Sandy Bridge's single requester at 0xa18c is admitted only at zero.
 * Write bit 0 directly. The masked-write prefix can persist in bit 16
 * after S3 even when the acknowledgment has already cleared. */
static void request_wake(bool enable) {
    store_reg(FORCE, enable ? 1u : 0u);
}

struct wake_poll { uint32_t count, last; };
static bool poll_wake_ack(bool set, struct wake_poll *poll) {
    uint64_t start = timer_monotonic_us();
    for (unsigned i = 0; i < 50000 && timer_monotonic_us() - start < 20000; i++) {
        uint32_t ack = RD(ACK);
        if (poll) *poll = (struct wake_poll){i + 1, ack};
        if (ack == UINT32_MAX) return false;
        if ((ack & 1) == set && (!set || (!(RD(0x13805c) & 7) && !(RD(0x138060) & 7)))) return true;
    }
    return false;
}

static bool wake_ack(bool set) {
    return poll_wake_ack(set, NULL);
}
#endif
#if SRVROS_PRO81_PRIVATE >= 3
#include "pro81_wake.inc"
#elif SRVROS_PRO81_PRIVATE == 2
#include "pro81_flip.inc"
#endif

#ifdef SRVROS_PRO81_NORMAL
enum pro81_display_result pro81_display_init(struct limine_framebuffer *fb,
#else
enum pro81_display_result pro81_private_trial(struct limine_framebuffer *fb,
#endif
                                              const struct limine_memmap_response *map) {
    enum pro81_display_result result = observe(INTEL_BOOT_PRO81, fb, map);
    if (result != PRO81_CAPTURED) return result;
    result = PRO81_REFUSED;
    const char *stage = "bridge";
    trial.fb = fb;
    trial.root = vmm_kernel_address_space();
    trial.gpu = pci_find_by_class(3, 0);
    trial.pch = pci_find_by_class(6, 1);
    trial.bridge = pci_find_by_class(6, 0);
    if (!trial.bridge || trial.bridge->bus || trial.bridge->device || trial.bridge->function ||
        pci_read_config32(trial.bridge, 0) != 0x01048086 || !resources(trial.gpu, trial.pch)) goto done;
    trial.cap = pci_read_config32(trial.bridge, 0xe4);
    trial.table_bytes = ((pci_read_config16(trial.gpu, 0x50) >> 8) & 3u) << 20;
    console_printf("pro81-private: capid=%x ggtt_bytes=%u\n", (uint64_t)trial.cap, (uint64_t)trial.table_bytes);
    if (trial.table_bytes != 0x100000 && trial.table_bytes != 0x200000) goto done;
    stage = "dma";
    /* Only the fused-off VT-d configuration can use physical addresses here. */
    if (trial.cap == UINT32_MAX || !(trial.cap & (1u << 23))) goto done;
    stage = "access";
    if (!display_present_handoff_idle() || !display_access_acquire(0x810126, &trial.display)) goto done;
    if (!display_access_pin(&trial.display)) goto done;
    stage = "protection";
    if (!scanout_interval_protect_boot_framebuffer(MMIO, APERTURE, BAR_BYTES, BOOT_FENCE) ||
        !scanout_interval_import_firmware(&trial.inherited, MMIO, APERTURE, BAR_BYTES,
            BOOT_FENCE, (struct scanout_space_range){4096, 4096})) goto done;
    trial.gate = scanout_boot_gate_enter(&trial, MMIO, APERTURE, BAR_BYTES, BOOT_FENCE);
    stage = "uc";
    if (!trial.gate || !identity() || !intel_alias_ram_prepare(&trial.ram, map) || !memory_ok(false)) goto done;
    stage = "mapping";
    if (!map_registers()) goto done;
    for (unsigned i = 0; i < 2; i++) {
        stage = "reservation";
        if (!scanout_interval_claim_gpu_only(&trial.ranges[i], MMIO, APERTURE, BAR_BYTES,
                BOOT_FENCE, trial.table_bytes, slots[i])) goto done;
        trial.serial[i] = trial.ranges[i].serial;
        stage = "backing";
        uint64_t pa = pmm_alloc_frames_above_tagged(SLOT_PAGES, 0x10000000, PMM_FRAME_DMA);
        if (!pa) goto done;
        trial.buffers[i] = (struct vmm_alias_span){(uintptr_t)pmm_phys_to_virt(pa), pa, SLOT_PAGES};
        if ((pa & 4095) || pa < 0x10000000 || pa > 0x80000000 - SLOT_BYTES) goto done;
    }
    stage = "wb";
    if (!held() || !memory_ok(true)) goto done;
#if SRVROS_PRO81_PRIVATE >= 6
    trial.arb = RD(0x45000);
    if (trial.arb == UINT32_MAX) goto done;
#endif
    trial.flips = RD(FLIPS);
    console_printf("pro81-private: ram=%x,%x flips=%u force=%x ack=%x cursor=%x,%x sprites=%x,%x fbc=%x\n",
        trial.buffers[0].physical, trial.buffers[1].physical, (uint64_t)trial.flips,
        (uint64_t)RD(FORCE), (uint64_t)RD(ACK), (uint64_t)RD(0x70080), (uint64_t)RD(0x700c0),
        (uint64_t)RD(0x72180), (uint64_t)RD(0x73180), (uint64_t)RD(0x43208));
    stage = "inventory";
    if (!census(true)) goto done;
#if SRVROS_PRO81_PRIVATE >= 3
    stage = "survey-mismatch";
    if (!survey_matches() || !census(false)) goto done;
#else
    if (trial.occupied) {
#if SRVROS_PRO81_PRIVATE == 1
        stage = "survey-drift";
        if (route(0, trial.flips) && census(false) && route(0, trial.flips) &&
            framebuffer(fb, trial.root)) {
            describe_table();
            stage = "occupied";
        }
#endif
        goto done;
    }
#endif
    stage = "readers";
    if (!route(0, trial.flips) || RD(FORCE) || (RD(ACK) & 1)) goto done;
    stage = "verify";
    if (!paint() || !memory_ok(true) || !census(false) || !route(0, trial.flips) ||
        RD(FORCE) || (RD(ACK) & 1) || !framebuffer(fb, trial.root)) goto done;
#if SRVROS_PRO81_PRIVATE >= 3
    result = wake_trial(&stage);
#else
    console_printf("pro81-private: verified buffers=2 pages=%u gpu=%x,%x tables=2\n",
        (uint64_t)SLOT_PAGES, (uint64_t)FIRST, (uint64_t)SECOND);
#if SRVROS_PRO81_PRIVATE == 2
    result = flip_once(&stage);
#else
    result = PRO81_CAPTURED;
    stage = "reserved";
#endif
#endif
done:
#ifdef SRVROS_PRO81_NORMAL
    /* Keep the checked kernel mappings and boot reservations. A console
     * between clients needs neither a display pin nor a wake request. */
    if (result == PRO81_CAPTURED) {
        if (!display_access_unpin(&trial.display) || !display_access_release(&trial.display, true))
            result = PRO81_MAPPING_FAULT;
        else if (display_present_prepare_session(fb, &motion_backend, 0x810126, &trial.display)) {
            trial.runtime = trial.registered = true;
            if (pwm_requested) {
                bool bound = backlight_bind_pro81_session((struct backlight_io){NULL, pwm_read, pwm_write}, owns_pwm);
                console_printf("pro81-backlight: presenter=%u\n", (uint64_t)bound);
            }
            console_printf("pro81-display: ready buffers=2 maps=%u bound=0 wake=0\n", (uint64_t)trial.mapped);
            return PRO81_CAPTURED;
        } else {
            trial.display = (struct display_access_token){0};
            result = PRO81_REFUSED;
            stage = "registration";
        }
    }
#endif
    if (result != PRO81_MAPPING_FAULT && !unmap_registers()) result = PRO81_MAPPING_FAULT;
    if (result != PRO81_MAPPING_FAULT && trial.gate &&
        !scanout_boot_gate_leave(&trial, trial.gate)) result = PRO81_MAPPING_FAULT;
    if (result != PRO81_MAPPING_FAULT && trial.display.epoch) {
        if ((display_access_pinned(&trial.display) && !display_access_unpin(&trial.display)) ||
            !display_access_release(&trial.display, true)) result = PRO81_MAPPING_FAULT;
    }
    if (result == PRO81_MAPPING_FAULT) {
        (void)display_access_release(&trial.display, false);
    } else if (!trial.published) {
        for (unsigned i = 0; i < 2; i++) {
            if (trial.buffers[i].physical && !trial.conflict) pmm_free_frame_range(trial.buffers[i].physical, SLOT_PAGES);
            if (trial.serial[i]) scanout_interval_release(&trial.ranges[i]);
        }
    }
#if SRVROS_PRO81_PRIVATE == 7
    console_printf("pro81-fitter: bit29_high_samples=%u\n", (uint64_t)trial.fitter_high);
#endif
    console_printf("pro81-private: stage=%s exposed=%u bound=%u arms=%u latched=%u maps=%u quarantine=%u\n",
        stage, (uint64_t)trial.published, (uint64_t)trial.written, (uint64_t)trial.arms,
        (uint64_t)trial.latched, (uint64_t)trial.mapped, (uint64_t)(result == PRO81_MAPPING_FAULT));
    return result;
}
#undef DESKTOP_PHASE
#undef RD
