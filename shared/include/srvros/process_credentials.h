#ifndef SRVROS_PROCESS_CREDENTIALS_H
#define SRVROS_PROCESS_CREDENTIALS_H

#include <stdint.h>

/* SYS_PROCESS_CREDENTIALS arguments following the operation:
 * GET(out), DROP(uid, gid), DROP_TERMINAL(uid, gid),
 * CHOWN(path, uid, gid), ACCESS(path, mode), LOCAL_NAME(out),
 * DROP_LOCAL(uid, gid, name), DROP_TERMINAL_LOCAL(uid, gid, name).
 * DROP is a one-way transition for a trusted launcher. ACCESS uses
 * the low three permission bits (read 4, write 2, search/execute 1).
 * A CHOWN field of UINT64_MAX leaves that field unchanged. */
enum {
    SRV_PROCESS_CREDENTIALS_GET = 1,
    SRV_PROCESS_CREDENTIALS_DROP,
    SRV_PROCESS_CREDENTIALS_CHOWN,
    SRV_PROCESS_CREDENTIALS_ACCESS,
    SRV_PROCESS_CREDENTIALS_DROP_TERMINAL,
    SRV_PROCESS_CREDENTIALS_LOCAL_NAME,
    SRV_PROCESS_CREDENTIALS_DROP_LOCAL,
    SRV_PROCESS_CREDENTIALS_DROP_TERMINAL_LOCAL,
};

#define SRV_LOCAL_ACCOUNT_NAME_BYTES 32u
#define SRV_LOCAL_ACCOUNT_SHARED_ROOT "/fat/shared"
#define SRV_LOCAL_ACCOUNT_HOME_PREFIX "/fat/home/local-"

struct srv_process_credentials {
    uint64_t uid;
    uint64_t gid;
};

struct srv_process_local_name { char name[SRV_LOCAL_ACCOUNT_NAME_BYTES]; };

#endif
