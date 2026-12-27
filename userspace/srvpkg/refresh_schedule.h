#ifndef SRVPKG_REFRESH_SCHEDULE_H
#define SRVPKG_REFRESH_SCHEDULE_H
#include <srvros/sys.h>
#include <errno.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#define NORMAL_INTERVAL (6u * 3600)
#define FIRST_RETRY 15u
#define MAX_RETRY 3600u

static int refresh_online(void) {
    struct srv_net_status_info net = {0};
    /* Outbound HTTPS also works on client-only links. */
    return srv_net_status_info(&net) >= 0 && net.initialized && net.local_ip &&
        (!(net.link_flags & SRV_NET_LINK_KNOWN) || (net.link_flags & SRV_NET_LINK_UP));
}

static inline int refresh_loop(const char *label, const char *success,
                               const char *(*check)(const char *), const char *home) {
    unsigned retry = FIRST_RETRY;
    for (;;) {
        unsigned delay = FIRST_RETRY;
        if (refresh_online()) {
            const char *error = check(home);
            if (error) {
                delay = retry;
                retry = retry * 2 > MAX_RETRY ? MAX_RETRY : retry * 2;
                printf("%s: %s Retrying in %u seconds.\n", label, error, delay);
            } else {
                retry = FIRST_RETRY;
                delay = NORMAL_INTERVAL;
                printf("%s: %s Next check in %u seconds.\n", label, success, delay);
            }
            fflush(stdout);
        }
        if (home) {
            /* A profile worker receives the desktop lifetime pipe on stdin. */
            struct pollfd stop = {.fd = 0, .events = POLLIN};
            int result;
            do result = poll(&stop, 1, (int)delay * 1000); while (result < 0 && errno == EINTR);
            if (result) return result < 0;
            continue;
        }
        struct timespec remaining = {.tv_sec = delay};
        while (nanosleep(&remaining, &remaining) < 0)
            if (errno != EINTR) return 1;
    }
}
#endif
