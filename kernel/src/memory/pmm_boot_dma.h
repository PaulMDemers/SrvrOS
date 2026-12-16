#ifndef PMM_BOOT_DMA_H
#define PMM_BOOT_DMA_H
#include <stdbool.h>
#include <stdint.h>

/* Caller proves each complete page is bootloader-reclaimable. Only
 * strengthen existing reservations. No unpin or transfer of ownership. */
bool pmm_pin_boot_dma(uint64_t command_page, uint64_t receive_page);
bool pmm_boot_dma_held(uint64_t command_page, uint64_t receive_page);
#endif
