#ifndef SRVROS_PMM_DMA_H
#define SRVROS_PMM_DMA_H

#include <srvros/pmm.h>

/* DMA broker only. Caller owns the exact allocation and has confirmed
 * device, translation and interrupt retirement before freeing it. */
bool pmm_dma_retire(uint64_t physical, uint64_t frames);
#endif
