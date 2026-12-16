#ifndef SRVROS_PRO81_NETWORK_S3_H
#define SRVROS_PRO81_NETWORK_S3_H

#include <stdbool.h>

struct pci_device;
/* Caller has retired the active NIC's DMA and parked the scheduler. */
bool pro81_network_s3_save(const struct pci_device *active);
bool pro81_network_s3_include_sdxc(void);
bool pro81_network_s3_restore(const struct pci_device *active);
void pro81_network_s3_trace(const char *phase);

#endif
