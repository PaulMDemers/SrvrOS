/* Drive the service loop without changing the clock or using the network. */
#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#define main ca_refresh_main
#define nanosleep simulated_sleep
#include "../userspace/ca-refresh/main.c"
#undef main
#define main system_update_main
#include "../userspace/system-update/main.c"
#undef main
#undef nanosleep

static unsigned step, attempts, interrupted;
static const unsigned delays[] = {
    15, 15, 15, 15,                 /* offline */
    15, 30, 60, 120, 240, 480, 960, 1920, 3600, 3600,
    21600, 15                       /* success resets the retry delay */
};

long srv_net_status_info(struct srv_net_status_info *net) {
    if (step == 0) return -1;
    net->initialized = step > 1;
    net->local_ip = step > 2;
    net->link_flags = SRV_NET_LINK_KNOWN | (step > 3 ? SRV_NET_LINK_UP | SRV_NET_LINK_CLIENT_ONLY : 0);
    return 0;
}

const char *repo_load_ca(char **bundle, enum ca_action action) {
    assert(action == CA_BACKGROUND && step >= 4 && !*bundle);
    return ++attempts == 11 ? NULL : "Simulated failure.";
}

const char *package_system(int argc, char **argv) {
    assert(step >= 4 && argc == 2 && !strcmp(argv[0], "auto-update") && !strcmp(argv[1], "check"));
    return ++attempts == 11 ? NULL : "Simulated failure.";
}

int simulated_sleep(const struct timespec *request, struct timespec *remaining) {
    if (step == 14 && !interrupted) {
        assert(request->tv_sec == 21600);
        remaining->tv_sec = 9000;
        interrupted = 1;
        errno = EINTR;
        return -1;
    }
    assert(request->tv_sec == (step == 14 ? 9000 : delays[step]));
    if (++step < sizeof(delays) / sizeof(delays[0])) return 0;
    errno = EINVAL;
    return -1;
}

int main(void) {
    assert(ca_refresh_main() == 1);
    assert(attempts == 12 && step == sizeof(delays) / sizeof(delays[0]));
    puts("ca-refresh: PASS network readiness, client-only link, bounded retries, interruption and reset");
    step = attempts = interrupted = 0;
    assert(system_update_main() == 1);
    assert(attempts == 12 && step == sizeof(delays) / sizeof(delays[0]));
    puts("system-update: PASS automatic check dispatch and scheduling");
    return 0;
}
