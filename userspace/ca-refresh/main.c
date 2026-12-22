/* Boot-owned trust refresh. No profile, application catalog or package keys. */
#include "../srvpkg/repository.h"
#include <srvros/sys.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#define NORMAL_INTERVAL (6u * 3600)
#define FIRST_RETRY 15u
#define MAX_RETRY 3600u

static int online(void) {
    struct srv_net_status_info net = {0};
    /* Outbound HTTPS also works on client-only links. */
    return srv_net_status_info(&net) >= 0 && net.initialized && net.local_ip &&
        (!(net.link_flags & SRV_NET_LINK_KNOWN) || (net.link_flags & SRV_NET_LINK_UP));
}

int main(void) {
    unsigned retry = FIRST_RETRY;
    for (;;) {
        unsigned delay = FIRST_RETRY;
        if (online()) {
            char *bundle = NULL;
            const char *error = repo_load_ca(&bundle, CA_BACKGROUND);
            free(bundle);
            if (error) {
                delay = retry;
                retry = retry * 2 > MAX_RETRY ? MAX_RETRY : retry * 2;
                printf("ca-refresh: %s Retrying in %u seconds.\n", error, delay);
            } else {
                retry = FIRST_RETRY;
                delay = NORMAL_INTERVAL;
                printf("ca-refresh: trust verified. Next check in %u seconds.\n", delay);
            }
            fflush(stdout);
        }
        struct timespec remaining = {.tv_sec = delay};
        while (nanosleep(&remaining, &remaining) < 0)
            if (errno != EINTR) return 1;
    }
}
