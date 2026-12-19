#pragma once
#include <stdbool.h>
bool ap_probe_run(const char *cmdline);
bool air72_park_edge(unsigned phase,bool end);
void air72_park_stop(void);
#ifdef SRVROS_AIR72_IDLE
bool air72_idle_edge(unsigned phase,bool end);
void air72_idle_cancel(void);
void air72_idle_report(void);
#endif
