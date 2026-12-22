#pragma once
#include <stdbool.h>
#include <stdint.h>
/* False means unsafe retirement or failed USB synchronization. */
bool air62_scanout_observe(const char release[16], bool panel_bound, bool backing, bool ggtt);
#ifdef SRVROS_AIR62_PRESENT
bool air62_scanout_can_reopen(void);
bool air62_scanout_reopen(const char release[16],uint64_t hold,bool temporary,bool *closed);
#endif
