/* The supervisor controls scheduling. The live installer checks a separate
 * admin enrollment on every run, including before the journaled commit. */
#include "../srvpkg/repository.h"
#include "../srvpkg/refresh_schedule.h"

static const char *check_system(const char *home) {
    (void)home;
    char *args[] = {"auto-update", "check", NULL};
    return package_system(2, args);
}

int main(void) {
    return refresh_loop("system-update", "check complete.", check_system, NULL);
}
