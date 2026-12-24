#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <limine.h>
#include <srvros/pci.h>
#include <srvros/pro112_surface.h>

static const uint64_t va = 0xffff800090000000ull;
static uint64_t start = 0x90000000;
static unsigned calls, missing, gap;

static bool translate(uint64_t addr, uint64_t *phys) {
    assert(addr == va + calls * 4096);
    calls++;
    if (calls == missing) return false;
    *phys = start + (addr - va) + (calls == gap ? 4096 : 0);
    return true;
}

static void check(const struct pci_device *gpu, const struct limine_framebuffer *fb,
                  const char *expected, unsigned pages, uint64_t offset) {
    struct pro112_surface result = {1, 1};
    calls = 0;
    assert(!strcmp(pro112_surface_check(gpu, fb, translate, &result), expected));
    assert(result.pages == pages && result.offset == offset);
    bool failed_walk = !strcmp(expected, "outside") || !strcmp(expected, "unmapped") ||
        !strcmp(expected, "discontinuous");
    assert(calls == pages + failed_walk);
}

int main(void) {
    struct pci_device gpu = {.device=2, .vendor_id=0x8086, .device_id=0x0d26, .revision=8,
        .class_code=3, .bar={[2]=0x9000000c}};
    struct limine_framebuffer fb = {.address=(void *)(uintptr_t)va, .width=2880,
        .height=1800, .pitch=11776, .bpp=32, .memory_model=LIMINE_FRAMEBUFFER_RGB,
        .red_mask_size=8, .red_mask_shift=16, .green_mask_size=8, .green_mask_shift=8,
        .blue_mask_size=8};
    check(&gpu, &fb, "contiguous", 5175, 0);
    start = 0xa0000000 - 5175 * 4096;
    check(&gpu, &fb, "contiguous", 5175, start - 0x90000000);
    start += 4096;
    check(&gpu, &fb, "outside", 0, 0);
    start = 0x8ffff000;
    check(&gpu, &fb, "outside", 0, 0);
    start = 0x90000001;
    check(&gpu, &fb, "outside", 0, 0);
    start = 0x90100000;
    missing = 5175;
    check(&gpu, &fb, "unmapped", 5174, 0);
    missing = 0;
    gap = 2048;
    check(&gpu, &fb, "discontinuous", 2047, 0);
    gap = 0;
    check(NULL, &fb, "gpu", 0, 0);
    check(&gpu, NULL, "geometry", 0, 0);
    gpu.device_id = 0x0a26;
    check(&gpu, &fb, "gpu", 0, 0);
    gpu.device_id = 0x0d26;
    gpu.bar[3] = 1;
    check(&gpu, &fb, "bar2", 0, 0);
    gpu.bar[3] = 0;
    fb.pitch = 11520;
    check(&gpu, &fb, "geometry", 0, 0);
    fb.pitch = 11776;
    fb.red_mask_shift = 0;
    check(&gpu, &fb, "format", 0, 0);
    fb.red_mask_shift = 16;
    fb.address = (void *)(uintptr_t)(UINT64_MAX - 4095);
    check(&gpu, &fb, "address", 0, 0);
    puts("Pro11,2 firmware surface checks passed");
}
