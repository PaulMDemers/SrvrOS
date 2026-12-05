#ifndef SRVROS_MONITOR_H
#define SRVROS_MONITOR_H
#include <stdint.h>

void monitor_run(void);
void monitor_run_a1466_capture(void);
void monitor_restart(void);
void monitor_poweroff(void);
int64_t monitor_poweroff_control(uint64_t operation);

#endif
