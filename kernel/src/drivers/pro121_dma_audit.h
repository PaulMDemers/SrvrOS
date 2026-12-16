#ifndef SRVROS_PRO121_DMA_AUDIT_H
#define SRVROS_PRO121_DMA_AUDIT_H
#include <stdbool.h>
#include <stdint.h>
/* Boot snapshot. The visitor validates each nonempty driver-owned range
 * before the driver may inspect that range. No transfer of ownership. */
typedef bool (*pro121_dma_visit)(uint64_t physical,uint64_t pages);
bool pro121_xhci_pages(pro121_dma_visit visit);
bool pro121_hda_pages(pro121_dma_visit visit);
#endif
