#pragma once
#include <stdbool.h>
#include <stdint.h>

/* Check the read-only 20 ms boot observation against the same +/-0.2%
 * timing envelope as the launch calculation, allowing line quantization. */
static bool home_clock_span(unsigned lines,uint64_t low,uint64_t high) {
    return lines && lines<2*1646 && low>=19000 && low<=high && high<=21000 &&
        (lines-1)*5440ull*998<=(high+1)*537000 &&
        (lines+1)*5440ull*1002>=(low-1)*537000;
}
