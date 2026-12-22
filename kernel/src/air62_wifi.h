#pragma once
#include <stdbool.h>
#include <stdint.h>

struct air62_wifi_status {
    bool attached,started,published,connected,configured,removed,retired,closed;
    uint64_t tx,rx;
    unsigned rows;
};
bool air62_wifi_run(bool (*launch)(void));
struct air62_wifi_status air62_wifi_status(void);
