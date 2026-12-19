#ifndef SRVROS_PRO112_SURFACE_H
#define SRVROS_PRO112_SURFACE_H

#include <stdbool.h>
#include <stdint.h>

struct limine_framebuffer;
struct pci_device;

struct pro112_surface {
    uint64_t offset;
    unsigned pages;
};

/* A contiguous CPU aperture view says nothing about GGTT backing or ownership. */
const char *pro112_surface_check(const struct pci_device *gpu,
    const struct limine_framebuffer *fb, bool (*translate)(uint64_t, uint64_t *),
    struct pro112_surface *result);

#endif
