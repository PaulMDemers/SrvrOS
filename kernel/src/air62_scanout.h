#pragma once
#include <stdbool.h>
/* False means unsafe retirement or failed USB synchronization. */
bool air62_scanout_observe(const char release[16], bool panel_bound, bool backing, bool ggtt);
