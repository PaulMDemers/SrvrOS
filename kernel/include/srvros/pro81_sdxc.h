#ifndef SRVROS_PRO81_SDXC_H
#define SRVROS_PRO81_SDXC_H

#include <stdbool.h>

enum pro81_sdxc_mode { PRO81_SDXC_PROBE, PRO81_SDXC_READ, PRO81_SDXC_MOUNT, PRO81_SDXC_WRITE };
/* Before userspace, with the kernel address space active. Only WRITE modifies the card. */
const char *pro81_sdxc_probe(enum pro81_sdxc_mode mode, bool *safe);

#endif
