#include <limine.h>
#include <stdint.h>
#include <srvros/console.h>
#include <srvros/display_profile.h>
#include <srvros/pci.h>
#include <srvros/pro81_s3_display.h>
#include <srvros/timer.h>
#include <srvros/vmm.h>

/* Sandy Bridge CPU display and Cougar Point PCH display, LVDS on pipe A. */
#define ENABLE (1u << 31)
#define ACTIVE (1u << 30)
#define FDI_LANES (7u << 19)
#define FDI_TX_PLL (1u << 14)
#define FDI_RX_PLL (1u << 13)
#define FDI_RX_PCDCLK (1u << 4)
#define FDI_TX_PATTERN (3u << 28)
#define FDI_RX_PATTERN (3u << 8)
#define FDI_TX_SWING (0x3fu << 22)
#define FDI_TX_ENHANCE (1u << 18)
#define FDI_RX_ENHANCE (1u << 6)
#define FDI_BIT_LOCK (1u << 8)
#define FDI_SYMBOL_LOCK (1u << 9)
#define FDI_TU_SIZE (0x3fu << 25)
#define PANEL_UNLOCK 0xabcd0000u
#define PANEL_TARGET_ON 1u
#define PANEL_BITS 7u
#define PANEL_SEQUENCE_IN_PROGRESS (7u << 27)
#define DPLL_A_ROUTE 8u
#define FENCE_OFFSET 0x100000u
#define FENCE_COUNT 16u
#define FENCE_VALID 1u
#define GGTT_OFFSET 0x200000u
#define GGTT_MAX_PAGES 2048u

static const uint64_t window = 0xffffc001f3200000ull;
static const uint32_t mmio_pages[] = {
    0x41000, 0x45000, 0x48000, 0x60000, 0x61000, 0x64000, 0x68000,
    0x70000, 0x71000, 0xc6000, 0xc7000, 0xc8000, 0xe0000, 0xe1000,
    0xe4000, 0xf0000, 0xf1000, 0xf2000, FENCE_OFFSET, GGTT_OFFSET, GGTT_OFFSET + 4096,
};

enum {
    VGA_CTL = 0x41000, WATERMARK = 0x45100, CPU_PWM_CTL = 0x48250,
    CPU_PWM_DUTY = 0x48254, PIPE_SRC = 0x6001c, CPU_VSYNC_SHIFT = 0x60028,
    CPU_DATA_M1 = 0x60030, TX_CTL = 0x60100, TX_CTL_B = 0x61100,
    CPU_DP_A = 0x64000, PANEL_FITTER = 0x68080,
    PIPE_CTL = 0x70008, FRAME_COUNT = 0x70040, PLANE_CTL = 0x70180,
    PLANE_OFFSET = 0x70184, PLANE_STRIDE = 0x70188, PLANE_SURF = 0x7019c,
    PLANE_TILE = 0x701a4, PIPE_CTL_B = 0x71008, PLANE_CTL_B = 0x71180,
    PCH_DPLL_A = 0xc6014, PCH_DPLL_B = 0xc6018,
    PCH_FP_A0 = 0xc6040, PCH_DREF = 0xc6200, PCH_RAWCLK = 0xc6204, DPLL_SEL = 0xc7000,
    PANEL_STATUS = 0xc7200, PANEL_CONTROL = 0xc7204, PANEL_ON_DELAYS = 0xc7208,
    PANEL_OFF_DELAYS = 0xc720c, PANEL_DIVISOR = 0xc7210,
    PCH_PWM_CTL = 0xc8250, PCH_PWM_PERIOD = 0xc8254,
    PCH_VSYNC_SHIFT = 0xe0028, TRANS_DP_A = 0xe0300, PCH_LVDS = 0xe1180,
    TRANS_CTL = 0xf0008, RX_CTL = 0xf000c, RX_MISC = 0xf0010,
    RX_IIR = 0xf0014, RX_IMR = 0xf0018, RX_TU = 0xf0030, TRANS_TIMING_CTL = 0xf0064,
    TRANS_CTL_B = 0xf1008, RX_CTL_B = 0xf100c, TRANS_CTL_C = 0xf2008,
};

static struct {
    uint32_t timings[6], ratios[4];
    uint32_t pipe, plane, stride, src, watermark, vsync_shift;
    uint32_t tx, rx, rx_misc, trans, trans_timing, lvds;
    uint32_t dref, rawclk, dpll_sel, dpll, fp[2];
    uint32_t panel_control, panel_delays[3], cpu_pwm, cpu_duty, pch_pwm, pch_period;
    uint64_t fences[FENCE_COUNT];
    uint32_t ggtt[GGTT_MAX_PAGES];
    unsigned ggtt_count, framebuffer_fence;
    bool captured;
} saved;

#ifdef SRVROS_PRO81_S3_DISPLAY_HOST_TEST
uint32_t pro81_test_read(uint32_t reg);
void pro81_test_write(uint32_t reg, uint32_t value);
#endif

static uint32_t read_reg(uint32_t reg) {
#ifdef SRVROS_PRO81_S3_DISPLAY_HOST_TEST
    return pro81_test_read(reg);
#else
    return *(const volatile uint32_t *)(uintptr_t)(window + reg);
#endif
}

static void write_reg(uint32_t reg, uint32_t value) {
#ifdef SRVROS_PRO81_S3_DISPLAY_HOST_TEST
    pro81_test_write(reg, value);
#else
    *(volatile uint32_t *)(uintptr_t)(window + reg) = value;
#endif
    (void)read_reg(reg);
}

static bool wait_bits(uint32_t reg, uint32_t mask, uint32_t expected, unsigned attempts, unsigned delay_us) {
    for (unsigned i = 0; i < attempts; i++) {
        uint32_t value = read_reg(reg);
        if (value != UINT32_MAX && (value & mask) == expected) return true;
        if (!timer_delay_us(delay_us)) break;
    }
    console_printf("pro81-display-s3: timeout reg=%x mask=%x expected=%x observed=%x\n",
        (uint64_t)reg, (uint64_t)mask, (uint64_t)expected, (uint64_t)read_reg(reg));
    return false;
}

static bool unmap_display(unsigned pages) {
    bool clean = true;
    while (pages) {
        uint32_t offset = mmio_pages[--pages];
        uint64_t old;
        if (!vmm_unmap_page(window + offset, &old) || old != 0xa0000000ull + offset)
            clean = false;
    }
    if (!clean) console_write("pro81-display-s3: MMIO mapping retirement failed\n");
    return clean;
}

static bool map_display(bool writable) {
    const struct pci_device *gpu = pci_find_by_class(3, 0);
    const struct pci_device *pch = pci_find_by_class(6, 1);
    if (!display_profile_is_pro81() || !vmm_kernel_root_current(vmm_kernel_address_space()) ||
        !gpu || gpu->bus || gpu->device != 2 || gpu->function || gpu->revision != 9 ||
        !pch || pch->bus || pch->device != 31 || pch->function ||
        pci_read_config32(pch, 0) != 0x1c498086 ||
        pci_read_config32(gpu, 0) != 0x01268086 || pci_read_config32(gpu, 0x2c) != 0x00db106b ||
        pci_read_config32(gpu, 0x10) != 0xa0000004 || pci_read_config32(gpu, 0x14) ||
        pci_read_config32(gpu, 0x18) != 0x9000000c || pci_read_config32(gpu, 0x1c) ||
        pci_read_config16(gpu, 4) != 7) {
        console_write("pro81-display-s3: refused PCI profile or kernel context\n");
        return false;
    }

    for (unsigned i = 0; i < sizeof mmio_pages / sizeof mmio_pages[0]; i++) {
        uint32_t offset = mmio_pages[i];
        uint64_t flags = VMM_PAGE_NO_EXECUTE | VMM_PAGE_CACHE_DISABLE | VMM_PAGE_WRITE_THROUGH;
        if (writable && offset < GGTT_OFFSET) flags |= VMM_PAGE_WRITABLE;
        if (!vmm_map_page(window + offset, 0xa0000000ull + offset, flags)) {
            (void)unmap_display(i);
            console_printf("pro81-display-s3: refused MMIO mapping offset=%x\n", (uint64_t)offset);
            return false;
        }
    }
    return true;
}

static bool only_lvds_route(void) {
    const uint32_t others[] = {PIPE_CTL_B, PLANE_CTL_B, TX_CTL_B, TRANS_CTL_B, RX_CTL_B,
        TRANS_CTL_C, TRANS_DP_A, CPU_DP_A, 0xe1100, 0xe1140, 0xe1150, 0xe1160,
        0xe4100, 0xe4200, 0xe4300};
    for (unsigned i = 0; i < sizeof others / sizeof others[0]; i++) {
        if (read_reg(others[i]) & ENABLE) {
            console_printf("pro81-display-s3: refused other display route reg=%x\n", (uint64_t)others[i]);
            return false;
        }
    }
    return (read_reg(PCH_LVDS) & (3u << 29)) == 0;
}

static uint64_t read_fence(unsigned index) {
    uint32_t offset = FENCE_OFFSET + 8 * index;
    return ((uint64_t)read_reg(offset + 4) << 32) | read_reg(offset);
}

/* The GOP provides a linear CPU view of the X-tiled scanout at aperture
 * offset zero. Admit its complete mapping and the fence that untile it. */
static bool capture_ggtt(const struct limine_framebuffer *fb) {
    if (!fb || fb->width != 1280 || fb->height != 800 || fb->bpp != 32 ||
        fb->memory_model != LIMINE_FRAMEBUFFER_RGB || fb->red_mask_size != 8 ||
        fb->green_mask_size != 8 || fb->blue_mask_size != 8 || fb->red_mask_shift != 16 ||
        fb->green_mask_shift != 8 || fb->blue_mask_shift != 0 || fb->pitch != saved.stride ||
        fb->pitch < 5120 || fb->pitch > 8192 || (fb->pitch & 511) ||
        (uintptr_t)fb->address % 4096) return false;
    uintptr_t base = (uintptr_t)fb->address;
    unsigned pages = (fb->height * fb->pitch + 4095) / 4096;
    uint64_t first;
    if (!vmm_virt_to_phys(base, &first) || first != 0x90000000ull || pages > GGTT_MAX_PAGES) {
        console_write("pro81-display-s3: refused CPU framebuffer aperture\n");
        return false;
    }

    for (unsigned i = 0; i < pages; i++) {
        uint64_t offset = 4096ull * i, physical;
        uint32_t entry = read_reg(GGTT_OFFSET + 4 * i);
        if (!(entry & 1) || entry == UINT32_MAX || !(entry & 0xfffff000u) ||
            !vmm_virt_to_phys(base + offset, &physical) || physical != first + offset) {
            console_printf("pro81-display-s3: refused framebuffer page=%u cpu_base=%x gtt=%x\n",
                (uint64_t)i, first, (uint64_t)entry);
            return false;
        }
        saved.ggtt[i] = entry;
    }
    unsigned fence = FENCE_COUNT;
    for (unsigned i = 0; i < FENCE_COUNT; i++) {
        uint64_t value = read_fence(i);
        if (value == UINT64_MAX) return false;
        saved.fences[i] = value;
        if (!(value & FENCE_VALID) || (value & 0xfffff000ull)) continue;
        uint32_t high = value >> 32;
        if ((value & 2) || ((high & 0xfffu) + 1) * 128 != fb->pitch ||
            (high & 0xfffff000u) < (pages - 1) * 4096 || fence < FENCE_COUNT)
            return false;
        fence = i;
    }
    if (fence == FENCE_COUNT) {
        console_write("pro81-display-s3: refused missing framebuffer fence\n");
        return false;
    }
    uint32_t framebuffer_end = (saved.fences[fence] >> 32) & 0xfffff000u;
    for (unsigned i = 0; i < FENCE_COUNT; i++) {
        if (i != fence && (saved.fences[i] & FENCE_VALID) &&
            (saved.fences[i] & 0xfffff000ull) <= framebuffer_end) {
            console_printf("pro81-display-s3: refused framebuffer fence overlap index=%u\n", (uint64_t)i);
            return false;
        }
    }
    saved.framebuffer_fence = fence;
    saved.ggtt_count = pages;
    console_printf("pro81-display-s3: framebuffer=%x stride=%u ggtt_pages=%u first=%x last=%x\n",
        first, fb->pitch, (uint64_t)pages, (uint64_t)saved.ggtt[0], (uint64_t)saved.ggtt[pages - 1]);
    console_printf("pro81-display-s3: framebuffer fence=%u value=%x\n", (uint64_t)fence, saved.fences[fence]);
    return true;
}

static bool capture_mode(const struct limine_framebuffer *fb) {
    saved.pipe = read_reg(PIPE_CTL);
    saved.plane = read_reg(PLANE_CTL);
    saved.stride = read_reg(PLANE_STRIDE);
    saved.src = read_reg(PIPE_SRC);
    saved.vsync_shift = read_reg(CPU_VSYNC_SHIFT);
    saved.watermark = read_reg(WATERMARK);
    saved.lvds = read_reg(PCH_LVDS);
    saved.trans = read_reg(TRANS_CTL);
    saved.trans_timing = read_reg(TRANS_TIMING_CTL);
    saved.tx = read_reg(TX_CTL);
    saved.rx = read_reg(RX_CTL);
    saved.rx_misc = read_reg(RX_MISC);
    saved.dref = read_reg(PCH_DREF);
    saved.rawclk = read_reg(PCH_RAWCLK);
    saved.dpll_sel = read_reg(DPLL_SEL);
    unsigned pll = saved.dpll_sel & 1u;
    saved.dpll = read_reg(PCH_DPLL_A + 4 * pll);
    saved.fp[0] = read_reg(PCH_FP_A0 + 8 * pll);
    saved.fp[1] = read_reg(PCH_FP_A0 + 8 * pll + 4);
    saved.panel_control = read_reg(PANEL_CONTROL) & PANEL_BITS;
    saved.cpu_pwm = read_reg(CPU_PWM_CTL);
    saved.cpu_duty = read_reg(CPU_PWM_DUTY);
    saved.pch_pwm = read_reg(PCH_PWM_CTL);
    saved.pch_period = read_reg(PCH_PWM_PERIOD);
    for (unsigned i = 0; i < 3; i++) saved.panel_delays[i] = read_reg(PANEL_ON_DELAYS + 4 * i);
    for (unsigned i = 0; i < 6; i++) saved.timings[i] = read_reg(0x60000 + 4 * i);
    saved.ratios[0] = read_reg(CPU_DATA_M1);
    saved.ratios[1] = read_reg(CPU_DATA_M1 + 4);
    saved.ratios[2] = read_reg(CPU_DATA_M1 + 0x10);
    saved.ratios[3] = read_reg(CPU_DATA_M1 + 0x14);

    console_printf("pro81-display-s3: capture pipe=%x plane=%x trans=%x lvds=%x tx=%x rx=%x\n",
        (uint64_t)saved.pipe, (uint64_t)saved.plane, (uint64_t)saved.trans, (uint64_t)saved.lvds,
        (uint64_t)saved.tx, (uint64_t)saved.rx);
    console_printf("pro81-display-s3: capture dref=%x dpll_sel=%x dpll=%x panel=%x src=%x stride=%u\n",
        (uint64_t)saved.dref, (uint64_t)saved.dpll_sel, (uint64_t)saved.dpll, (uint64_t)saved.panel_control,
        (uint64_t)saved.src, (uint64_t)saved.stride);
    if (!only_lvds_route() || !(read_reg(VGA_CTL) & ENABLE) || (read_reg(PANEL_FITTER) & ENABLE) ||
        saved.pipe != 0xc0000050u || saved.plane != 0x98004400u || saved.lvds != 0x80300302u ||
        !(saved.trans & ACTIVE) || !(saved.tx & FDI_TX_PLL) || !(saved.rx & FDI_RX_PLL) ||
        !(saved.tx & saved.rx & ENABLE) || ((saved.tx ^ saved.rx) & FDI_LANES) ||
        (saved.dpll_sel & ~1u) != DPLL_A_ROUTE || !(saved.dpll & ENABLE) ||
        saved.src != ((1279u << 16) | 799u) || (saved.timings[0] & 0xffffu) != 1279 ||
        (saved.timings[3] & 0xffffu) != 799 || (saved.ratios[0] & FDI_TU_SIZE) != FDI_TU_SIZE ||
        !saved.ratios[1] || !saved.ratios[2] || !saved.ratios[3] || !saved.panel_delays[2] ||
        saved.dref == UINT32_MAX || saved.rawclk == UINT32_MAX || saved.dpll == UINT32_MAX ||
        saved.fp[0] == UINT32_MAX || saved.fp[1] == UINT32_MAX ||
        saved.rx_misc == UINT32_MAX || saved.vsync_shift == UINT32_MAX ||
        !(saved.panel_control & PANEL_TARGET_ON) || !(read_reg(PANEL_STATUS) & ENABLE) ||
        !(saved.cpu_pwm & saved.pch_pwm & ENABLE) || !(saved.cpu_duty & 0xffff) ||
        (saved.cpu_duty & 0xffff) > (saved.pch_period >> 16) ||
        read_reg(PLANE_SURF) || read_reg(PLANE_OFFSET) || read_reg(PLANE_TILE)) {
        console_write("pro81-display-s3: refused captured LVDS mode\n");
        return false;
    }
    for (unsigned i = 0; i < 6; i++) {
        uint32_t limit = saved.timings[i / 3 * 3] >> 16;
        uint32_t start = saved.timings[i] & 0xffffu, end = saved.timings[i] >> 16;
        if (start >= end || end > limit || limit >= (i < 3 ? 1600u : 1000u)) {
            console_printf("pro81-display-s3: refused timing reg=%x value=%x\n",
                (uint64_t)(0x60000 + 4 * i), (uint64_t)saved.timings[i]);
            return false;
        }
    }
    if (!capture_ggtt(fb)) {
        console_write("pro81-display-s3: refused inherited framebuffer\n");
        return false;
    }
    return true;
}

bool pro81_s3_display_capture(const struct limine_framebuffer *fb) {
    if (!map_display(false)) return false;
    bool captured = capture_mode(fb);
    bool unmapped = unmap_display(sizeof mmio_pages / sizeof mmio_pages[0]);
    saved.captured = captured && unmapped;
    return saved.captured;
}

static bool ggtt_unchanged(void) {
    for (unsigned i = 0; i < saved.ggtt_count; i++) {
        uint32_t actual = read_reg(GGTT_OFFSET + 4 * i);
        if (actual != saved.ggtt[i]) {
            console_printf("pro81-display-s3: refused changed GGTT page=%u saved=%x wake=%x\n",
                (uint64_t)i, (uint64_t)saved.ggtt[i], (uint64_t)actual);
            return false;
        }
    }
    return true;
}

static bool fences_compatible(bool *needs_restore) {
    for (unsigned i = 0; i < FENCE_COUNT; i++) {
        uint64_t current = read_fence(i);
        if (current == saved.fences[i]) continue;
        if (current & FENCE_VALID) {
            console_printf("pro81-display-s3: refused changed fence=%u saved=%x wake=%x\n",
                (uint64_t)i, saved.fences[i], current);
            return false;
        }
        if (i == saved.framebuffer_fence) {
            *needs_restore = true;
        } else if (saved.fences[i] & FENCE_VALID) {
            console_printf("pro81-display-s3: disjoint fence left disabled index=%u saved=%x\n",
                (uint64_t)i, saved.fences[i]);
        }
    }
    return true;
}

static bool restore_framebuffer_fence(void) {
    unsigned fence = saved.framebuffer_fence;
    uint32_t offset = FENCE_OFFSET + 8 * fence;
    uint64_t value = saved.fences[fence];
    write_reg(offset, 0);
    write_reg(offset + 4, (uint32_t)(value >> 32));
    write_reg(offset, (uint32_t)value);
    bool restored = read_fence(fence) == value;
    console_printf("pro81-display-s3: framebuffer fence_restored=%u\n", (uint64_t)restored);
    return restored;
}

static bool train_fdi(uint32_t tx, uint32_t rx) {
    const uint32_t levels[] = {0, 0x3a, 0x39, 0x38}; /* Sandy Bridge B stepping. */
    uint32_t imr = read_reg(RX_IMR);
    write_reg(RX_IMR, imr & ~(FDI_BIT_LOCK | FDI_SYMBOL_LOCK));
    write_reg(RX_TU, saved.ratios[0] & FDI_TU_SIZE);
    write_reg(RX_MISC, saved.rx_misc);

    bool locked = false;
    for (unsigned i = 0; i < sizeof levels / sizeof levels[0] && !locked; i++) {
        uint32_t swing = levels[i] << 22;
        write_reg(RX_IIR, FDI_BIT_LOCK | FDI_SYMBOL_LOCK);
        write_reg(TX_CTL, tx | swing | ENABLE);
        write_reg(RX_CTL, rx | ENABLE);
        uint32_t bit_status = timer_delay_us(500) ? read_reg(RX_IIR) : 0;
        uint32_t symbol_status = 0;
        if (bit_status != UINT32_MAX && (bit_status & FDI_BIT_LOCK)) {
            write_reg(RX_IIR, FDI_BIT_LOCK);
            write_reg(TX_CTL, tx | swing | (1u << 28) | ENABLE);
            write_reg(RX_CTL, rx | (1u << 8) | ENABLE);
            symbol_status = timer_delay_us(500) ? read_reg(RX_IIR) : 0;
            locked = symbol_status != UINT32_MAX && (symbol_status & FDI_SYMBOL_LOCK);
        }
        console_printf("pro81-display-s3: fdi swing=%x bit_status=%x symbol_status=%x locked=%u\n",
            (uint64_t)levels[i], (uint64_t)bit_status, (uint64_t)symbol_status, (uint64_t)locked);
        if (locked) {
            write_reg(RX_IIR, FDI_SYMBOL_LOCK);
            write_reg(TX_CTL, tx | swing | FDI_TX_PATTERN | FDI_TX_ENHANCE | ENABLE);
            write_reg(RX_CTL, rx | FDI_RX_PATTERN | FDI_RX_ENHANCE | ENABLE);
        } else {
            write_reg(TX_CTL, tx);
            write_reg(RX_CTL, rx);
            if (!timer_delay_us(100)) break;
        }
    }
    write_reg(RX_IMR, imr);
    return locked && timer_delay_us(1000);
}

static bool frames_advance(void) {
    uint32_t frame = read_reg(FRAME_COUNT);
    for (unsigned i = 0; i < 50; i++) {
        if (!timer_delay_us(1000)) break;
        uint32_t now = read_reg(FRAME_COUNT);
        if (now != UINT32_MAX && now != frame) return true;
    }
    console_write("pro81-display-s3: pipe A frame counter did not advance\n");
    return false;
}

static bool pipe_visible(void) {
    return read_reg(PIPE_CTL) == saved.pipe && read_reg(PLANE_CTL) == saved.plane &&
        read_reg(PIPE_SRC) == saved.src && read_reg(PLANE_STRIDE) == saved.stride &&
        !read_reg(PLANE_SURF) && (read_reg(TRANS_CTL) & ACTIVE) &&
        (read_reg(TX_CTL) & read_reg(RX_CTL) & ENABLE) &&
        read_reg(PCH_LVDS) == saved.lvds &&
        (read_reg(PANEL_STATUS) & (ENABLE | ACTIVE | PANEL_SEQUENCE_IN_PROGRESS)) == (ENABLE | ACTIVE) &&
        (read_reg(PANEL_CONTROL) & PANEL_BITS) == saved.panel_control &&
        read_reg(CPU_PWM_CTL) == saved.cpu_pwm && (read_reg(CPU_PWM_DUTY) & 0xffff) == (saved.cpu_duty & 0xffff) &&
        read_reg(PCH_PWM_CTL) == saved.pch_pwm && read_reg(PCH_PWM_PERIOD) == saved.pch_period &&
        frames_advance();
}

static void darken_failed_mode(void) {
    write_reg(CPU_PWM_CTL, read_reg(CPU_PWM_CTL) & ~ENABLE);
    write_reg(PCH_PWM_CTL, read_reg(PCH_PWM_CTL) & ~ENABLE);
    write_reg(PANEL_CONTROL, PANEL_UNLOCK);
    (void)wait_bits(PANEL_STATUS, ENABLE, 0, 500, 1000);
    write_reg(PLANE_CTL, read_reg(PLANE_CTL) & ~ENABLE);
    write_reg(PLANE_SURF, 0);
    write_reg(PIPE_CTL, read_reg(PIPE_CTL) & ~(ENABLE | ACTIVE));
    (void)wait_bits(PIPE_CTL, ACTIVE, 0, 50, 1000);
    write_reg(PCH_LVDS, read_reg(PCH_LVDS) & ~ENABLE);
    write_reg(TX_CTL, read_reg(TX_CTL) & ~ENABLE);
    write_reg(RX_CTL, read_reg(RX_CTL) & ~ENABLE);
    write_reg(TRANS_CTL, read_reg(TRANS_CTL) & ~(ENABLE | ACTIVE));
    if (wait_bits(TRANS_CTL, ACTIVE, 0, 50, 1000)) {
        write_reg(DPLL_SEL, read_reg(DPLL_SEL) & ~DPLL_A_ROUTE);
        write_reg(PCH_DPLL_A + 4 * (saved.dpll_sel & 1u), saved.dpll & ~ENABLE);
        write_reg(RX_CTL, read_reg(RX_CTL) & ~FDI_RX_PCDCLK);
        write_reg(TX_CTL, read_reg(TX_CTL) & ~FDI_TX_PLL);
        write_reg(RX_CTL, read_reg(RX_CTL) & ~FDI_RX_PLL);
    }
    write_reg(PANEL_CONTROL, saved.panel_control & 2u);
}

static const char *program_display(void) {
    write_reg(VGA_CTL, read_reg(VGA_CTL) | ENABLE);
    write_reg(PCH_RAWCLK, saved.rawclk);
    write_reg(PCH_DREF, saved.dref & ~(3u << 13));
    if (!timer_delay_us(200)) return "clock-reference";
    write_reg(PCH_DREF, saved.dref);
    if (!timer_delay_us(200)) return "clock-reference";

    write_reg(PANEL_CONTROL, PANEL_UNLOCK);
    for (unsigned i = 0; i < 3; i++) write_reg(PANEL_ON_DELAYS + 4 * i, saved.panel_delays[i]);
    /* LVDS port selection and lane power precede enabling its PLL. */
    write_reg(PCH_LVDS, saved.lvds);
    uint32_t tx = saved.tx & ~(ENABLE | FDI_TX_PATTERN | FDI_TX_SWING | FDI_TX_ENHANCE);
    uint32_t rx = saved.rx & ~(ENABLE | FDI_RX_PATTERN | FDI_RX_ENHANCE);
    write_reg(RX_CTL, rx & ~FDI_RX_PCDCLK);
    if (!timer_delay_us(200)) return "fdi-rx-clock";
    write_reg(RX_CTL, rx);
    if (!timer_delay_us(200)) return "fdi-rx-clock";
    write_reg(TX_CTL, tx);
    if (!timer_delay_us(100)) return "fdi-tx-clock";

    for (unsigned i = 0; i < 6; i++) write_reg(0x60000 + 4 * i, saved.timings[i]);
    write_reg(PIPE_SRC, saved.src);
    write_reg(CPU_VSYNC_SHIFT, saved.vsync_shift);
    write_reg(CPU_DATA_M1, saved.ratios[0]);
    write_reg(CPU_DATA_M1 + 4, saved.ratios[1]);
    write_reg(CPU_DATA_M1 + 0x10, saved.ratios[2]);
    write_reg(CPU_DATA_M1 + 0x14, saved.ratios[3]);
    write_reg(WATERMARK, saved.watermark);
    write_reg(PIPE_CTL, saved.pipe & ~ACTIVE);
    /* The enable request precedes FDI training. The pipe need not report
     * active until the PCH link and pixel clock have been configured. */
    if ((read_reg(PIPE_CTL) & ~ACTIVE) != (saved.pipe & ~ACTIVE)) return "pipe-request";
    write_reg(PLANE_OFFSET, 0);
    write_reg(PLANE_TILE, 0);
    write_reg(PLANE_STRIDE, saved.stride);
    write_reg(PLANE_CTL, saved.plane);
    write_reg(PLANE_SURF, 0);
    if (!train_fdi(tx, rx)) return "fdi-training";

    unsigned pll = saved.dpll_sel & 1u;
    uint32_t pll_reg = PCH_DPLL_A + 4 * pll;
    write_reg(PCH_FP_A0 + 8 * pll, saved.fp[0]);
    write_reg(PCH_FP_A0 + 8 * pll + 4, saved.fp[1]);
    write_reg(DPLL_SEL, saved.dpll_sel);
    write_reg(pll_reg, saved.dpll & ~ENABLE);
    if (!timer_delay_us(150)) return "pch-dpll";
    write_reg(pll_reg, saved.dpll);
    if (!timer_delay_us(200) || !(read_reg(pll_reg) & ENABLE)) return "pch-dpll";
    for (unsigned i = 0; i < 6; i++) write_reg(0xe0000 + 4 * i, saved.timings[i]);
    write_reg(PCH_VSYNC_SHIFT, saved.vsync_shift);
    write_reg(TRANS_TIMING_CTL, saved.trans_timing | ENABLE);
    write_reg(TRANS_CTL, saved.trans & ~ACTIVE);
    if (!wait_bits(TRANS_CTL, ACTIVE, ACTIVE, 100, 1000)) return "pch-transcoder";
    if (!wait_bits(PIPE_CTL, ACTIVE, ACTIVE, 100, 1000) || !frames_advance()) return "pipe-scanout";

    /* Reassert the LVDS port with its transcoder and pixel clock active. */
    write_reg(PCH_LVDS, saved.lvds);
    if (!wait_bits(PANEL_STATUS, ACTIVE, ACTIVE, 100, 1000)) return "panel-assets";
    write_reg(PANEL_CONTROL, PANEL_UNLOCK | PANEL_TARGET_ON);
    if (!wait_bits(PANEL_STATUS, ENABLE | ACTIVE | PANEL_SEQUENCE_IN_PROGRESS,
                   ENABLE | ACTIVE, 2000, 1000)) return "panel-power";

    /* The CPU PWM duty write is ignored until its PWM is enabled. */
    write_reg(CPU_PWM_CTL, saved.cpu_pwm & ~ENABLE);
    write_reg(CPU_PWM_CTL, saved.cpu_pwm);
    write_reg(CPU_PWM_DUTY, saved.cpu_duty);
    write_reg(PCH_PWM_PERIOD, saved.pch_period);
    write_reg(PCH_PWM_CTL, saved.pch_pwm & ~ENABLE);
    write_reg(PCH_PWM_CTL, saved.pch_pwm);
    write_reg(PANEL_CONTROL, saved.panel_control);
    console_printf("pro81-display-s3: panel_status=%x panel_control=%x lvds=%x cpu_pwm=%x cpu_duty=%x pch_pwm=%x period=%x\n",
        (uint64_t)read_reg(PANEL_STATUS), (uint64_t)read_reg(PANEL_CONTROL), (uint64_t)read_reg(PCH_LVDS),
        (uint64_t)read_reg(CPU_PWM_CTL), (uint64_t)read_reg(CPU_PWM_DUTY),
        (uint64_t)read_reg(PCH_PWM_CTL), (uint64_t)read_reg(PCH_PWM_PERIOD));
    return pipe_visible() ? NULL : "panel-readback";
}

bool pro81_s3_display_restore(void) {
    if (!saved.captured || !map_display(true)) return false;
    uint32_t pipe = read_reg(PIPE_CTL), plane = read_reg(PLANE_CTL), trans = read_reg(TRANS_CTL);
    uint32_t panel = read_reg(PANEL_STATUS), lvds = read_reg(PCH_LVDS);
    console_printf("pro81-display-s3: wake pipe=%x plane=%x trans=%x lvds=%x panel=%x\n",
        (uint64_t)pipe, (uint64_t)plane, (uint64_t)trans, (uint64_t)lvds, (uint64_t)panel);
    console_printf("pro81-display-s3: wake tx=%x rx=%x dpll_a=%x dpll_b=%x cpu_pwm=%x pch_pwm=%x\n",
        (uint64_t)read_reg(TX_CTL), (uint64_t)read_reg(RX_CTL), (uint64_t)read_reg(PCH_DPLL_A),
        (uint64_t)read_reg(PCH_DPLL_B), (uint64_t)read_reg(CPU_PWM_CTL), (uint64_t)read_reg(PCH_PWM_CTL));

    const char *refusal = "wake-state";
    bool fence_needs_restore = false;
    if (only_lvds_route() && ggtt_unchanged() && fences_compatible(&fence_needs_restore)) {
        if (!fence_needs_restore && pipe_visible()) {
            refusal = NULL;
        } else if (pipe != UINT32_MAX && plane != UINT32_MAX && trans != UINT32_MAX &&
                   panel != UINT32_MAX && lvds != UINT32_MAX &&
                   !((pipe | trans) & (ENABLE | ACTIVE)) && !((plane | lvds | panel) & ENABLE) &&
                   !((read_reg(TX_CTL) | read_reg(RX_CTL) | read_reg(PCH_DPLL_A) |
                      read_reg(PCH_DPLL_B) | read_reg(CPU_PWM_CTL) | read_reg(PCH_PWM_CTL)) & ENABLE)) {
            if (fence_needs_restore && !restore_framebuffer_fence()) {
                refusal = "framebuffer-fence";
            } else {
                refusal = program_display();
                if (refusal) darken_failed_mode();
            }
        }
    }

    bool retired = unmap_display(sizeof mmio_pages / sizeof mmio_pages[0]);
    console_printf("pro81-display-s3: result=%s stage=%s mapping_retired=%u\n",
        !refusal && retired ? "PASS" : "INCOMPLETE", refusal ? refusal : "scanout",
        (uint64_t)retired);
    return !refusal && retired;
}
