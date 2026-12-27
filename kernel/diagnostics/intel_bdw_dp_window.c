#include "intel_bdw_dp_provider.h"
#include <srvros/vmm.h>

/* No mapping creation, permission upgrades or direct-map fallback. */
volatile uint32_t *bdw_dp_resolve_uc(void *ctx, uint64_t physical, bool store)
{
    const struct bdw_dp_window *w = ctx;
    if (!w || !w->root || (w->virtual_base & 4095) ||
        (w->virtual_base >> 47) != 0x1ffff || physical < 0xc0000000 ||
        physical >= 0xc0200000) return 0;
    uint64_t offset = physical - 0xc0000000;
    bool writable = false;
    switch (offset) {
    case 0xe4000: writable = true; break; /* PCH AUX B/C */
    case 0x64000: writable = w->link; break;
    case 0x45000: case 0xc4000: case 0xc6000: break;
    case 0x61000: case 0x71000:
        if (!w->link) return 0;
        writable = true;
        break;
    case 0x44000: case 0x46000: case 0x6f000: case 0x70000:
    case 0x7f000: case 0x130000:
        if (!w->link) return 0;
        break;
    default: return 0;
    }
    uint64_t va = w->virtual_base + offset;
    if (va < w->virtual_base || (store && !writable) ||
        !vmm_kernel_mmio_pat3_matches(w->root, va, physical, w->physical_bits, writable))
        return 0;
    return (volatile uint32_t *)(uintptr_t)va;
}
