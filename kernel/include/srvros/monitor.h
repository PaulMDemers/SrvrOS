#ifndef SRVROS_MONITOR_H
#define SRVROS_MONITOR_H
#include <stdint.h>
#include <stdbool.h>

bool monitor_air62_ssd(const char *cmdline, const char release[16], bool automatic, bool general, bool desktop, bool integrated);

void monitor_run(void);
void monitor_run_a1466_capture(void);
void monitor_restart(void);
void monitor_poweroff(void);
int64_t monitor_poweroff_control(uint64_t operation);

#endif
