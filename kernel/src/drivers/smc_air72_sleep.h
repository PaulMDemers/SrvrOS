#pragma once
#include <stdbool.h>
#include <stdint.h>

/* The Air7,2 foreground freezes Home before borrowing its SMC worker. */
struct air72_power_sample {
    uint64_t epoch, generation, fan, lid;
};
bool smc_air72_sleep_ready(void);
bool smc_air72_sleep_hold(struct air72_power_sample *before);
bool smc_air72_sleep_resume(void);
bool smc_air72_sleep_sample(struct air72_power_sample *out);
