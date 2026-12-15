#include <limine.h>
#include <srvros/console.h>
#include <srvros/display_profile.h>
#include <srvros/intel_boot_claim.h>
#include <srvros/pro81_display_probe.h>
#include <srvros/timer.h>
#include <srvros/vmm.h>
#include "pro81_display_regs.h"

/* Dedicated RAM boot. No shared S3 state, PCI stores, register acknowledgements
 * or reads of pixel data. Read only the 1,000 visible entries on GGTT page 0. */
#define COUNT(a) (sizeof(a) / sizeof((a)[0]))
enum { MMIO = 0xa0000000u, APERTURE = 0x90000000u, PAGES = 5120 * 800 / 4096 };
_Static_assert(PAGES * sizeof(uint32_t) <= 4096, "single GGTT observation page");
/* Separate from both the S3 window and the active USB workspace. */
static const uint64_t window = 0xffffc001f3600000ull;
static const uint32_t pages[] = {
    0x41000, 0x60000, 0x61000, 0x64000, 0x68000, 0x70000, 0x71000,
    0xe0000, 0xe1000, 0xe4000, 0xf0000, 0xf1000, 0xf2000, FENCE_OFFSET, GGTT_OFFSET
};

/* DSPSURFLIVE is the live primary address, distinct from programmed DSPSURF.
 * See Linux i915/display/i9xx_plane_regs.h, _DSPASURFLIVE (g4x+). */
enum {
    M_PIPE, M_SOURCE, M_PLANE, M_PITCH, M_SURFACE, M_LIVE, M_OFFSET,
    M_TILE, M_TX, M_RX, M_TRANS, M_LVDS, M_VGA
};
static const uint32_t controls[] = {
    [M_PIPE] = PIPE_CTL, [M_SOURCE] = PIPE_SRC, [M_PLANE] = PLANE_CTL, [M_PITCH] = PLANE_STRIDE,
    [M_SURFACE] = PLANE_SURF, [M_LIVE] = PLANE_LIVE, [M_OFFSET] = PLANE_OFFSET, [M_TILE] = PLANE_TILE,
    [M_TX] = TX_CTL, [M_RX] = RX_CTL, [M_TRANS] = TRANS_CTL, [M_LVDS] = PCH_LVDS, [M_VGA] = VGA_CTL
};
static const uint32_t inactive[] = {
    PANEL_FITTER, PIPE_CTL_B, PLANE_CTL_B, TX_CTL_B, TRANS_CTL_B, RX_CTL_B,
    TRANS_CTL_C, TRANS_DP_A, CPU_DP_A, 0xe1100, 0xe1140, 0xe1150, 0xe1160,
    0xe4100, 0xe4200, 0xe4300
};
/* Sandy Bridge PRM vol. 3 part 2, §3.5.3 (p. 127). PF_CTRL_1[29]
 * is reserved on this GPU and varies with the scaler disabled. Keep
 * bit 31 (enable) and every other bit in the comparison. */
static uint32_t inactive_mask(uint32_t reg) {
    return reg == PANEL_FITTER ? ~(1u << 29) : UINT32_MAX;
}

struct sample {
    uint32_t mode[COUNT(controls)], other[COUNT(inactive)], frame, entry_count;
    uint64_t time_us;
    uint64_t fences[FENCE_COUNT];
    uint32_t entries[PAGES];
};
static struct sample samples[2];

#ifdef SRVROS_PRO81_DISPLAY_HOST_TEST
extern uint32_t pro81_probe_read(uint32_t offset);
#else
static uint32_t pro81_probe_read(uint32_t offset) {
    return *(const volatile uint32_t *)(uintptr_t)(window + offset);
}
#endif

static bool resources(const struct pci_device *gpu, const struct pci_device *pch) {
    return gpu && !gpu->bus && gpu->device == 2 && !gpu->function && gpu->revision == 9 &&
        gpu->device_id == 0x0126 && gpu->vendor_id == 0x8086 &&
        pch && !pch->bus && pch->device == 31 && !pch->function &&
        pci_read_config32(pch, 0) == 0x1c498086 &&
        pci_read_config32(gpu, 0) == 0x01268086 && pci_read_config32(gpu, 8) == 0x03000009 &&
        pci_read_config32(gpu, 0x2c) == 0x00db106b && pci_read_config16(gpu, 4) == 7 &&
        pci_read_config32(gpu, 0x10) == (MMIO | 4) && !pci_read_config32(gpu, 0x14) &&
        pci_read_config32(gpu, 0x18) == (APERTURE | 12) && !pci_read_config32(gpu, 0x1c);
}

static bool mmio_safe(const struct limine_memmap_response *map) {
    if (!map || !map->entries || !map->entry_count || map->entry_count > 4096) return false;
    for (unsigned i = 0; i < map->entry_count; i++) {
        const struct limine_memmap_entry *e = map->entries[i];
        if (!e || e->length > UINT64_MAX - e->base) return false;
        if (e->length && e->base < MMIO + 0x400000 && e->base + e->length > MMIO &&
            e->type != LIMINE_MEMMAP_RESERVED) return false;
    }
    return true;
}

static bool framebuffer(const struct limine_framebuffer *fb, uint64_t root) {
    if (!fb || !fb->address || fb->width != 1280 || fb->height != 800 ||
        fb->pitch != 5120 || fb->bpp != 32 || fb->memory_model != LIMINE_FRAMEBUFFER_RGB ||
        fb->red_mask_size != 8 || fb->green_mask_size != 8 || fb->blue_mask_size != 8 ||
        fb->red_mask_shift != 16 || fb->green_mask_shift != 8 || fb->blue_mask_shift ||
        (uintptr_t)fb->address > UINT64_MAX - PAGES * 4096u) return false;
    for (unsigned i = 0; i < PAGES; i++) {
        uint64_t pa;
        if (!vmm_virt_to_phys_in_space(root, (uintptr_t)fb->address + i * 4096, &pa) ||
            pa != APERTURE + i * 4096) return false;
    }
    return true;
}

static bool mode_sample(struct sample *s, bool recheck) {
    for (unsigned i = 0; i < COUNT(controls); i++) {
        uint32_t value = pro81_probe_read(controls[i]);
        if (value == UINT32_MAX || (recheck && value != s->mode[i])) {
            console_printf("pro81-display: control=%x value=%x\n", (uint64_t)controls[i], (uint64_t)value);
            return false;
        }
        s->mode[i] = value;
    }
    for (unsigned i = 0; i < COUNT(inactive); i++) {
        uint32_t value = pro81_probe_read(inactive[i]) & inactive_mask(inactive[i]);
        if ((value & ENABLE) || (recheck && value != s->other[i])) {
            console_printf("pro81-display: other=%x value=%x\n", (uint64_t)inactive[i], (uint64_t)value);
            return false;
        }
        s->other[i] = value;
    }
    const uint32_t *m = s->mode;
    return m[M_PIPE] == 0xc0000050 && m[M_SOURCE] == ((1279u << 16) | 799) &&
        m[M_PLANE] == 0x98004400 && m[M_PITCH] == 5120 && !m[M_SURFACE] && !m[M_LIVE] && !m[M_OFFSET] && !m[M_TILE] &&
        (m[M_TX] & (ENABLE | FDI_TX_PLL)) == (ENABLE | FDI_TX_PLL) &&
        (m[M_RX] & (ENABLE | FDI_RX_PLL)) == (ENABLE | FDI_RX_PLL) &&
        !((m[M_TX] ^ m[M_RX]) & FDI_LANES) && (m[M_TRANS] & (ENABLE | ACTIVE)) == (ENABLE | ACTIVE) &&
        m[M_LVDS] == 0x80300302 && (m[M_VGA] & ENABLE);
}

static const char *capture(struct sample *s, const struct sample *prior) {
    if (!mode_sample(s, false)) return "route";
    s->time_us = timer_monotonic_us();
    s->frame = pro81_probe_read(FRAME_COUNT);
    for (unsigned i = 0; i < FENCE_COUNT; i++) {
        uint32_t reg = FENCE_OFFSET + 8 * i;
        uint32_t low = pro81_probe_read(reg), high = pro81_probe_read(reg + 4);
        uint64_t value = ((uint64_t)high << 32) | low;
        if (low == UINT32_MAX || high == UINT32_MAX ||
            (!i && value != 0x00fff02700000001ull) ||
            (i && (low & FENCE_VALID) && (i != 1 || value != 0x01fff02701000001ull)) ||
            (prior && value != prior->fences[i])) {
            console_printf("pro81-display: fence=%u value=%x\n", (uint64_t)i, value);
            return "fence";
        }
        s->fences[i] = value;
    }
    for (unsigned i = 0; i < PAGES; i++) {
        uint32_t pte = pro81_probe_read(GGTT_OFFSET + 4 * i);
        if (!(pte & 1) || pte == UINT32_MAX || !(pte & 0xfffff000u) ||
            (prior && pte != prior->entries[i])) {
            console_printf("pro81-display: page=%u pte=%x\n", (uint64_t)i, (uint64_t)pte);
            return "ggtt";
        }
        s->entries[i] = pte;
        s->entry_count++;
    }
    if (!mode_sample(s, true)) return "unstable-route";
    if (prior) {
        for (unsigned i = 0; i < COUNT(controls); i++)
            if (s->mode[i] != prior->mode[i]) return "changed-route";
        for (unsigned i = 0; i < COUNT(inactive); i++)
            if (s->other[i] != prior->other[i]) return "changed-route";
        uint64_t elapsed = s->time_us - prior->time_us;
        if (elapsed < 20000 || elapsed > 50000) return "timer";
        uint32_t delta = s->frame - prior->frame;
        if (!delta || delta > 3) return "frame-counter";
    }
    return NULL;
}

static enum pro81_display_result observe(unsigned client, const struct limine_framebuffer *fb,
                                             const struct limine_memmap_response *map) {
    uint64_t root = vmm_kernel_address_space(), pa;
    unsigned mapped = 0, retired = 0, taken = 0;
    const char *error = "platform";
    if (!display_profile_is_pro81_board()) goto done;
    error = "kernel-root";
    if (!vmm_diagnostic_sole_kernel_root(root)) goto done;
    error = "boot-client";
    if (intel_boot_policy() != client || intel_boot_claimed_client()) goto done;
    const struct pci_device *gpu = pci_find_by_class(3, 0), *pch = pci_find_by_class(6, 1);
    error = "resources";
    if (!resources(gpu, pch) || !mmio_safe(map) || !intel_boot_claim(client, gpu)) goto done;
    error = "framebuffer";
    if (!framebuffer(fb, root)) goto done;
    error = "mapping";
    for (; mapped < COUNT(pages); mapped++) {
        uint64_t va = window + pages[mapped];
        if (vmm_virt_to_phys_in_space(root, va, &pa) ||
            !vmm_map_page_in_space(root, va, MMIO + pages[mapped],
                VMM_PAGE_NO_EXECUTE | VMM_PAGE_CACHE_DISABLE | VMM_PAGE_WRITE_THROUGH)) {
            console_printf("pro81-display: mapping refused offset=%x\n", (uint64_t)pages[mapped]);
            goto done;
        }
    }
    for (unsigned pass = 0; pass < 2; pass++) {
        if (pass && !timer_delay_us(20000)) { error = "timer"; goto done; }
        error = "identity";
        if (!vmm_diagnostic_sole_kernel_root(root) || !intel_boot_check(client, gpu) ||
            !resources(gpu, pch) || !framebuffer(fb, root)) goto done;
        error = "mapping";
        for (unsigned i = 0; i < mapped; i++)
            if (!vmm_virt_to_phys_in_space(root, window + pages[i], &pa) || pa != MMIO + pages[i]) goto done;
        samples[pass] = (struct sample){0};
        taken++;
        error = capture(&samples[pass], pass ? &samples[0] : NULL);
        if (error) goto done;
    }
    if (!resources(gpu, pch) || !framebuffer(fb, root)) error = "identity";
done:
    for (unsigned i = mapped; i; i--) {
        uint64_t va = window + pages[i - 1], expected = MMIO + pages[i - 1];
        if (vmm_virt_to_phys_in_space(root, va, &pa) && pa == expected &&
            vmm_unmap_page_in_space(root, va, &pa) && pa == expected &&
            !vmm_virt_to_phys_in_space(root, va, &pa)) retired++;
    }
    for (unsigned i = 0; i < taken; i++) {
        const struct sample *s = &samples[i];
        console_printf("pro81-display: sample=%u pipe=%x src=%x plane=%x stride=%u surface=%x live=%x frame=%u\n",
            (uint64_t)i, (uint64_t)s->mode[M_PIPE], (uint64_t)s->mode[M_SOURCE], (uint64_t)s->mode[M_PLANE],
            (uint64_t)s->mode[M_PITCH], (uint64_t)s->mode[M_SURFACE], (uint64_t)s->mode[M_LIVE], (uint64_t)s->frame);
        console_printf("pro81-display: time_us=%u ggtt_pages=%u tile=%x offset=%x\n",
            s->time_us, (uint64_t)s->entry_count, (uint64_t)s->mode[M_TILE], (uint64_t)s->mode[M_OFFSET]);
        console_printf("pro81-display: tx=%x rx=%x trans=%x lvds=%x fence0=%x fence1=%x first=%x last=%x\n",
            (uint64_t)s->mode[M_TX], (uint64_t)s->mode[M_RX], (uint64_t)s->mode[M_TRANS], (uint64_t)s->mode[M_LVDS],
            s->fences[0], s->fences[1], (uint64_t)s->entries[0], (uint64_t)s->entries[PAGES-1]);
    }
    console_printf("pro81-display: status=%s mapped=%u retired=%u hardware_ownership=0 managed_pages=0\n",
        mapped != retired ? "retirement-fault" : error ? error : "stable",
        (uint64_t)mapped, (uint64_t)retired);
    return mapped != retired ? PRO81_MAPPING_FAULT : error ? PRO81_REFUSED : PRO81_CAPTURED;
}

enum pro81_display_result pro81_display_probe(const struct limine_framebuffer *fb,
                                             const struct limine_memmap_response *map) {
    return observe(INTEL_BOOT_OBSERVER, fb, map);
}

#if !defined(SRVROS_PRO81_PRIVATE) && !defined(SRVROS_PRO81_DISPLAY_HOST_TEST) && !defined(SRVROS_INTEL_GT_EARLY)
/* Share the validated desktop register set, without the private client. */
#define SRVROS_PRO81_NORMAL
#define SRVROS_PRO81_PRIVATE 7
#endif
#ifdef SRVROS_PRO81_PRIVATE
#include "pro81_private.inc"
#endif
