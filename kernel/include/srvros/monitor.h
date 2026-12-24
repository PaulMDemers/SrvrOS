#ifndef SRVROS_MONITOR_H
#define SRVROS_MONITOR_H
#include <stdint.h>
#include <stdbool.h>

enum air62_desktop_mode { AIR62_CAPTURE, AIR62_SESSION, AIR62_STANDARD, AIR62_HEALTH };
void monitor_air62_home(const char *cmdline, const char release[16], bool trial);
bool monitor_air62_ssd(const char *cmdline, const char release[16], bool automatic, bool general, bool desktop, enum air62_desktop_mode mode);

void monitor_run(void);
void monitor_run_a1466_capture(void);
void monitor_restart(void);
void monitor_poweroff(void);
int64_t monitor_poweroff_control(uint64_t operation);

#endif
