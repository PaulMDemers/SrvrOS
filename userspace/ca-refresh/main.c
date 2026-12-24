/* Boot-owned trust refresh. No profile, application catalog or package keys. */
#include "../srvpkg/repository.h"
#include "../srvpkg/refresh_schedule.h"

static const char *check_ca(const char *home) {
    (void)home;
    char *bundle = NULL;
    const char *error = repo_load_ca(&bundle, CA_BACKGROUND);
    free(bundle);
    return error;
}

int main(void) {
    return refresh_loop("ca-refresh", "trust verified.", check_ca, NULL);
}
