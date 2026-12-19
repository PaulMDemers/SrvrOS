#ifndef SRVROS_PRO81_SDXC_H
#define SRVROS_PRO81_SDXC_H

#include <stdbool.h>
#include <stdint.h>

enum pro81_sdxc_mode { PRO81_SDXC_PROBE, PRO81_SDXC_READ, PRO81_SDXC_MOUNT, PRO81_SDXC_WRITE };
/* Before userspace, with the kernel address space active. Only WRITE modifies the card. */
const char *pro81_sdxc_probe(enum pro81_sdxc_mode mode, bool *safe);
bool pro81_sdxc_desktop_start(bool trial);
int64_t pro81_sdxc_desktop_control(uint64_t operation);
bool pro81_sdxc_desktop_can_sleep(void);
bool pro81_sdxc_desktop_resume(bool routed);
void pro81_sdxc_desktop_capture(void);
bool pro81_sdxc_desktop_finish(bool automatic, bool *retired);

#endif
