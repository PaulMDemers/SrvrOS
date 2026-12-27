#ifndef SRVROS_PACKAGE_HISTORY_H
#define SRVROS_PACKAGE_HISTORY_H

#include <srvros/app_store.h>

/* Diagnostic only. Supply fixed action names and local diagnostics, never
 * command lines, paths, repository credentials or application arguments. */
void srv_package_log(const char *home, const char *action, const char *id,
                     const struct srv_package_identity *release, const char *error, const char *detail);
void srv_package_log_cleanup(const char *home, const struct srv_package_cleanup *cleaned, const char *error);
const char *srv_package_history(const char *home, const char *id, int failed);

#endif
