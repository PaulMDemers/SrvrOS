#ifndef SRVROS_PRO81_SLEEP_AML_H
#define SRVROS_PRO81_SLEEP_AML_H

#include <stdbool.h>
#include <stdint.h>

struct limine_memmap_response;

bool pro81_sleep_aml_open(void *rsdp, const struct limine_memmap_response *map, uint64_t facs);
bool pro81_sleep_aml_lid(bool enable);
bool pro81_sleep_aml_prepare(void);
bool pro81_sleep_aml_wake(void);
bool pro81_sleep_aml_close(void);

#endif
