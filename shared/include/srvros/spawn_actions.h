#ifndef SRVROS_SPAWN_ACTIONS_H
#define SRVROS_SPAWN_ACTIONS_H

#include <srvros/syscall_numbers.h>

/* Additional ordered POSIX actions, using the existing path field.
 * Native explicit-transfer and isolated terminal spawns do not accept these. */
#define SRV_SPAWN_FILE_ACTION_CHDIR 4

static inline int srv_spawn_action_has_path(unsigned type) {
    return type == SRV_SPAWN_FILE_ACTION_OPEN || type == SRV_SPAWN_FILE_ACTION_CHDIR;
}

#endif
