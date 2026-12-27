#ifndef SRVROS_POSIX_POLL_H
#define SRVROS_POSIX_POLL_H

#include <stddef.h>
#include <stdint.h>
#include <signal.h>
#include <time.h>

#include <srvros/syscall_numbers.h>

typedef size_t nfds_t;

struct pollfd {
    int fd;
    short events;
    short revents;
};

#define POLLIN SRV_POLLIN
#define POLLPRI 0x0002
#define POLLOUT SRV_POLLOUT
#define POLLERR SRV_POLLERR
#define POLLHUP SRV_POLLHUP
#define POLLNVAL SRV_POLLNVAL

#ifdef __cplusplus
extern "C" {
#endif

int poll(struct pollfd *fds, nfds_t nfds, int timeout);

int ppoll(struct pollfd *fds,nfds_t nfds,const struct timespec *timeout,const sigset_t *mask);

#ifdef __cplusplus
}
#endif

#endif
