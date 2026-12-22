#ifndef SRVROS_INIT_EDIMAX_TRIAL_H
#define SRVROS_INIT_EDIMAX_TRIAL_H

#include <stdbool.h>
int air_edimax_replug_main(const char *directory, bool surprise);
int air_gateway_trial_main(void);
int air_gateway_quick_main(void);
int edimax_http_trial_main(void);

#endif
