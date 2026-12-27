#ifndef SRVROS_POSIX_SYS_SELECT_H
#define SRVROS_POSIX_SYS_SELECT_H

#include <stddef.h>
#include <stdint.h>

#include <sys/time.h>
#include <signal.h>
#include <time.h>

/* Includes the current socket adapter's 1000..1007 descriptors. This does not
 * increase the number of simultaneously polled descriptors or kernel files. */
#define FD_SETSIZE 1024

typedef struct fd_set {
    uint64_t bits[(FD_SETSIZE + 63) / 64];
} fd_set;

#define FD_ZERO(set) do { \
    for (size_t fd_zero_i = 0; fd_zero_i < sizeof((set)->bits) / sizeof((set)->bits[0]); fd_zero_i++) { \
        (set)->bits[fd_zero_i] = 0; \
    } \
} while (0)

#define FD_SET(fd, set) do { \
    if ((fd) >= 0 && (fd) < FD_SETSIZE) { \
        (set)->bits[(fd) / 64] |= (1ull << ((fd) % 64)); \
    } \
} while (0)

#define FD_CLR(fd, set) do { \
    if ((fd) >= 0 && (fd) < FD_SETSIZE) { \
        (set)->bits[(fd) / 64] &= ~(1ull << ((fd) % 64)); \
    } \
} while (0)

#define FD_ISSET(fd, set) \
    ((fd) >= 0 && (fd) < FD_SETSIZE && (((set)->bits[(fd) / 64] & (1ull << ((fd) % 64))) != 0))

#ifdef __cplusplus
extern "C" {
#endif

int select(int nfds,
    fd_set *readfds,
    fd_set *writefds,
    fd_set *exceptfds,
    struct timeval *timeout);

int pselect(int nfds,fd_set *readfds,fd_set *writefds,fd_set *exceptfds,
    const struct timespec *timeout,const sigset_t *mask);

#ifdef __cplusplus
}
#endif

#endif
