#include <srvros/pro112_surface.h>
#include <srvros/pci.h>
#include <limine.h>

/* Match the observed Ubuntu BAR assignment. Never size a live BAR by writing it. */
enum { APERTURE_BASE = 0x90000000u, APERTURE_BYTES = 256u << 20, PAGE_BYTES = 4096 };
enum { WIDTH = 2880, HEIGHT = 1800, PITCH = 11776, SPAN = PITCH * HEIGHT };
_Static_assert(SPAN % PAGE_BYTES == 0, "Expected a page-aligned Retina span");

const char *pro112_surface_check(const struct pci_device *gpu,
    const struct limine_framebuffer *fb, bool (*translate)(uint64_t, uint64_t *),
    struct pro112_surface *result) {
    *result = (struct pro112_surface){0};
    if (!gpu || gpu->bus || gpu->device != 2 || gpu->function ||
        gpu->vendor_id != 0x8086 || gpu->device_id != 0x0d26 ||
        gpu->revision != 8 || gpu->class_code != 3 || gpu->subclass) return "gpu";
    if (gpu->bar[2] != (APERTURE_BASE | 0xcu) || gpu->bar[3]) return "bar2";
    if (!fb || !fb->address || fb->width != WIDTH || fb->height != HEIGHT ||
        fb->pitch != PITCH || fb->bpp != 32) return "geometry";
    if (fb->memory_model != LIMINE_FRAMEBUFFER_RGB ||
        fb->red_mask_size != 8 || fb->red_mask_shift != 16 ||
        fb->green_mask_size != 8 || fb->green_mask_shift != 8 ||
        fb->blue_mask_size != 8 || fb->blue_mask_shift != 0) return "format";

    uint64_t va = (uintptr_t)fb->address;
    if (va % PAGE_BYTES || va > UINT64_MAX - (SPAN - 1)) return "address";
    uint64_t first = 0;
    for (unsigned i = 0; i < SPAN; i += PAGE_BYTES) {
        uint64_t pa;
        if (!translate(va + i, &pa)) return "unmapped";
        if (!i) {
            if (pa % PAGE_BYTES || pa < APERTURE_BASE ||
                pa - APERTURE_BASE > APERTURE_BYTES - SPAN) return "outside";
            first = pa;
        }
        if (pa != first + i) return "discontinuous";
        result->pages++;
    }
    result->offset = first - APERTURE_BASE;
    return "contiguous";
}
