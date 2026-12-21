#ifndef SRVROS_INIT_HTTP_TRIAL_H
#define SRVROS_INIT_HTTP_TRIAL_H

#include <stdint.h>

/* Fixed example.com GET. Optional local work runs after the full request
 * is submitted and before the first receive, with the TCP socket open. */
unsigned trial_http_get(uint32_t ip, void (*during)(void *), void *context);

int air_reconnect_main(unsigned cycle);
int air_home_http_main(const char *directory, unsigned cycle);

#endif
