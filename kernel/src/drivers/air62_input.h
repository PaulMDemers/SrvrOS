#pragma once
#include <stdint.h>
enum air62_site { AIR62_WAIT, AIR62_SCAN, AIR62_UPLOAD };
struct air62_counts {
    uint64_t waits, scans, uploads, blocked, served, during_wait, pairs, rearmed, longest;
};
void air62_input_begin(void);
void air62_input_poll(enum air62_site site);
struct air62_counts air62_input_end(void);
