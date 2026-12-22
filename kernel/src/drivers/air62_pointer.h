#pragma once
#include <stdint.h>

/* Last pure trackpad motion dequeued since the previous submission.
 * No coordinates or keys are retained. */
struct air62_pointer {
    uint64_t oldest, newest, scan;
    unsigned drag;
};
struct air62_pointer air62_pointer_take(void);
