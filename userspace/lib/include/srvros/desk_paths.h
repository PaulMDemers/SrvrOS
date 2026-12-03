#ifndef SRVROS_DESK_PATHS_H
#define SRVROS_DESK_PATHS_H
#include <srvros/profile_session.h>
#define DESK_WORKSPACE_HOME SRV_PROFILE_LEGACY_WORK_HOME
#define DESK_RAM_HOME SRV_PROFILE_LEGACY_RAM_HOME
/* Invalid explicit profile context returns an empty path, never a fallback.
 * Application startup must reject this context before accessing files. */
static inline const char *desk_home(void) {
    struct srv_profile_session session;
    const char *desktop, *home;
    if (!srv_profile_session_from_env(&session)) return "";
    desktop = getenv("SRVROS_DESKTOP_HOME");
    home = getenv("HOME");
    if (session.id[0] || srv_profile_account_home_valid(session.home)) return desktop ? desktop : home;
    return !strcmp(session.home, DESK_WORKSPACE_HOME) ? DESK_WORKSPACE_HOME : DESK_RAM_HOME;
}
#endif
