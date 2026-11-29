#ifndef SRVROS_PRO81_SDXC_H
#define SRVROS_PRO81_SDXC_H

#include <stdbool.h>

/* Before userspace, with the kernel address space active. No card writes. */
const char *pro81_sdxc_probe(bool read_blocks, bool *safe);

#endif
