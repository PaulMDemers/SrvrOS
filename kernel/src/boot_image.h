#ifndef SRVROS_BOOT_IMAGE_H
#define SRVROS_BOOT_IMAGE_H
#include <stdint.h>

#define BOOT_IMAGE_BYTES (256ull << 20)
typedef const uint8_t *boot_image_mapper(const uint8_t *prefix, uint64_t stored);
const uint8_t *vmm_boot_image(const uint8_t *prefix, uint64_t stored);
void initramfs_init_mapped(const void *address, uint64_t size, boot_image_mapper *map);
#endif
