#ifndef SRVROS_SESSION_SCOPE_H
#define SRVROS_SESSION_SCOPE_H

#include <stdint.h>

/* SYS_SESSION_SCOPE(operation, token, payload): all payloads use version 1.
 * CREATE and CREATE_DESKTOP write a uint64_t token; EXEC takes struct srv_scope_exec;
 * STATUS takes struct srv_scope_status; other operations require null payload.
 * EXEC returns the detached root PID; REAP_RETIRED returns one if it reaps an orphan or
 * zero if none is claimable. Desktop queries are described below.
 * Only the creating process owns the token; a scope member cannot create one.
 * EXEC_DISPLAY uses the EXEC payload and requires a privileged owner. Its root
 * alone may use scoped display and input after dropping credentials.
 * TERMINATE lets the privileged owner request cancellation of active members
 * after revocation, without reaping them. Revoked plus zero members proves retirement,
 * not successful durable saves.
 * Nonzero exit count saturates and first_exit_status remains until release. */
#define SRV_SCOPE_VERSION 1u
#define SRV_SCOPE_CREATE 1u
#define SRV_SCOPE_EXEC 2u
#define SRV_SCOPE_REVOKE 3u
#define SRV_SCOPE_STATUS 4u
#define SRV_SCOPE_REAP_RETIRED 5u
#define SRV_SCOPE_RELEASE 6u
#define SRV_SCOPE_TERMINATE 7u
#define SRV_SCOPE_EXEC_DISPLAY 8u
#define SRV_SCOPE_CREATE_DESKTOP 9u
/* Only the compositor can park or lock itself or query its foreground state and
 * sibling count. These take a zero token. Only the privileged broker can
 * query or resume a parked compositor by its owned scope token. The PARKED
 * query returns zero for an active desktop or its park reason below. */
#define SRV_SCOPE_DESKTOP_PARK 10u
#define SRV_SCOPE_DESKTOP_FOREGROUND 11u
#define SRV_SCOPE_DESKTOP_PARKED 12u
#define SRV_SCOPE_DESKTOP_RESUME 13u
#define SRV_SCOPE_DESKTOP_OTHERS 14u
#define SRV_SCOPE_DESKTOP_LOCK 15u
#define SRV_SCOPE_DESKTOP_MANAGE 16u
#define SRV_SCOPE_DESKTOP_PASSWORD 17u
#define SRV_DESKTOP_PARK_MANAGE 3u
#define SRV_DESKTOP_PARK_PASSWORD 4u
#define SRV_DESKTOP_PARK_SWITCH 1u
#define SRV_DESKTOP_PARK_LOCK 2u
#define SRV_SCOPE_DESKTOP_LIMIT 2u

struct srv_exec_request;
struct srv_scope_exec {
    uint32_t version;
    uint32_t size;
    uint64_t reserved;
    const struct srv_exec_request *request;
};
struct srv_scope_status {
    uint32_t version;
    uint32_t size;
    uint64_t reserved;
    uint64_t revoked;
    uint64_t members;
    uint64_t nonzero_exits;
    uint64_t first_exit_status;
};
#endif
