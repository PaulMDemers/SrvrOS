#ifndef SRVROS_PRO81_SDXC_H
#define SRVROS_PRO81_SDXC_H

#include <stdbool.h>

enum pro81_sdxc_mode { PRO81_SDXC_PROBE, PRO81_SDXC_READ, PRO81_SDXC_MOUNT };
/* Before userspace, with the kernel address space active. No card writes. */
const char *pro81_sdxc_probe(enum pro81_sdxc_mode mode, bool *safe);

#endif
