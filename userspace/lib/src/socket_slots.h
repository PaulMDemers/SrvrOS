#ifndef SRVROS_SOCKET_SLOTS_H
#define SRVROS_SOCKET_SLOTS_H
#include <srvros/path_limits.h>
#include <sys/select.h>
/* Keep pseudo sockets representable in both fd_set and libuv's event table. */
#define POSIX_SOCKET_MAX SRV_OPEN_MAX
#define POSIX_SOCKET_BASE (FD_SETSIZE - POSIX_SOCKET_MAX)
_Static_assert(POSIX_SOCKET_BASE >= SRV_OPEN_MAX, "socket and native descriptors overlap");
#endif
