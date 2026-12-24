#ifndef SRVROS_FILE_PAGES_H
#define SRVROS_FILE_PAGES_H

#include <stdint.h>
#include <stdbool.h>

/* CPU0, IRQs excluded. One kernel window per live file content slot.
 * Capacities are page multiples. Failure leaves the old prefix intact. */
uint8_t *vmm_file_extend(uint64_t slot,const uint8_t *data,uint64_t old_size,uint64_t size);
void vmm_file_release(const uint8_t *data,uint64_t size);

bool vmm_unmap_file_page(uint64_t root,uint64_t page,uint64_t *frame);
#endif
