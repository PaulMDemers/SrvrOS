#include <srvros/dns_wire.h>
#include <srvros/path_limits.h>
#include <srvros/io_limits.h>
#include <srvros/resolver_trace.h>
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/ip.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <srvros/sys.h>
#include "socket_signal.h"

#include "socket_slots.h"
#include <srvros/ipv6.h>
#define REAL_SOCKET_OPTIONS_MAX SRV_OPEN_MAX

int __posix_signal_dispatch_pending(void);
int __posix_signal_dispatch_pending_restartable(void);
uint64_t __posix_event_capture_identity(int fd);
int __posix_event_identity_current(int fd, uint64_t identity);
ssize_t __posix_read_with_socket_error(int fd, void *buffer, size_t length, int *socket_error);
ssize_t __posix_write_with_socket_error(int fd, const void *buffer, size_t length, int *socket_error);

struct posix_socket {
    int v6only;
    unsigned multicast_if;
    int used;
    int domain;
    int type;
    int protocol;
    uint16_t port;
    uint32_t bind_ip;
    int loopback;
    int listener_fd;
    uint32_t peer_ip;
    uint16_t peer_port;
    int connected;
    int connecting;
    int listening;
    int shutdown_read;
    int shutdown_write;
    int so_reuseaddr;
    int so_rcvbuf;
    int so_sndbuf;
    int so_keepalive;
    int tcp_nodelay;
    int ipv4_ttl_preference; /* Zero means the kernel default. */
    struct linger so_linger;
    uint64_t fd_flags;
    char unix_path[SRV_UNIX_PATH_MAX];
};

struct real_socket_options {
    int domain;
    int used;
    int type;
    int so_reuseaddr;
    int so_rcvbuf;
    int so_sndbuf;
    int so_keepalive;
    int tcp_nodelay;
    struct linger so_linger;
};

static struct posix_socket sockets[POSIX_SOCKET_MAX];
static uint64_t socket_object_generations[POSIX_SOCKET_MAX];
static struct posix_socket *socket_slots[POSIX_SOCKET_MAX];
static uint64_t socket_descriptor_flags[POSIX_SOCKET_MAX];
/* Separate from cleared/copied records so close/reuse and dup cannot ABA. */
static uint64_t socket_generations[POSIX_SOCKET_MAX];
static struct real_socket_options real_options[REAL_SOCKET_OPTIONS_MAX];
static struct real_socket_options *real_option_slots[SRV_OPEN_MAX];
const struct in6_addr in6addr_any = IN6ADDR_ANY_INIT;
const struct in6_addr in6addr_loopback = IN6ADDR_LOOPBACK_INIT;

int __posix_socket_fork_ready(void) {
    for(unsigned i=0;i<POSIX_SOCKET_MAX;i++) if(socket_slots[i]) return 0;
    return 1;
}

static struct posix_socket *socket_at(int fd) {
    if (fd < POSIX_SOCKET_BASE || fd >= POSIX_SOCKET_BASE + POSIX_SOCKET_MAX) {
        return 0;
    }
    return socket_slots[fd - POSIX_SOCKET_BASE];
}

/* The backing descriptor is inherited only when at least one alias is.
 * Individual descriptor flags remain in the pseudo-descriptor table. */
static uint64_t socket_backing_flags(const struct posix_socket *socket) {
    for (int i = 0; i < POSIX_SOCKET_MAX; i++)
        if (socket_slots[i] == socket && !(socket_descriptor_flags[i] & SRV_FD_CLOEXEC)) return 0;
    return SRV_FD_CLOEXEC;
}

static int socket_sync_backing_flags(struct posix_socket *socket) {
    if (socket->listener_fd >= 0 &&
        srv_fcntl(socket->listener_fd, SRV_F_SETFD, socket_backing_flags(socket)) < 0) {
        errno = EBADF;
        return -1;
    }
    return 0;
}

static uint32_t sockaddr_ip_to_srv(uint32_t address) {
    return ntohl(address);
}

static uint32_t srv_ip_to_sockaddr(uint32_t ip) {
    return htonl(ip);
}

static int socket_trace_enabled(void) {
    const char *trace = getenv("SRVROS_SOCKET_TRACE");
    return trace != 0 && trace[0] != '\0' && trace[0] != '0';
}

static int fill_sockaddr(uint32_t ip,
    uint16_t port,
    struct sockaddr *addr,
    socklen_t *addrlen) {
    if (!addr || !addrlen) {
        errno = EINVAL;
        return -1;
    }
    struct sockaddr_in in = {0};
    in.sin_family = AF_INET;
    in.sin_port = htons(port);
    in.sin_addr.s_addr = srv_ip_to_sockaddr(ip);
    memcpy(addr, &in, *addrlen < sizeof(in) ? *addrlen : sizeof(in));
    *addrlen = sizeof(in);
    return 0;
}

static bool secondary_ipv4(struct srv_alt_ipv4 *info) {
    return !srv_syscall3(SYS_NET_IPV6,SRV_IP6_ADDRESS,SRV_IP4_ALT_INFO,(long)info) && info->address;
}
static bool secondary_interface(void) {
    unsigned char mac[16];
    return !srv_syscall3(SYS_NET_IPV6,SRV_IP6_ADDRESS,SRV_IP6_ALT_MAC,(long)mac);
}
#include "ipv6.inc"

static int fill_sockaddr_un(const char *path, struct sockaddr *addr, socklen_t *addrlen) {
    if (addr == 0 || addrlen == 0 || *addrlen < sizeof(struct sockaddr_un)) {
        errno = EINVAL;
        return -1;
    }
    struct sockaddr_un *un = (struct sockaddr_un *)addr;
    memset(un, 0, sizeof(*un));
    un->sun_family = AF_UNIX;
    if (path != 0) {
        strncpy(un->sun_path, path, sizeof(un->sun_path) - 1);
    }
    *addrlen = sizeof(*un);
    return 0;
}

static int sockaddr_un_path(const struct sockaddr *addr, socklen_t addrlen, char path[SRV_UNIX_PATH_MAX]) {
    if (addr == 0 || path == 0 || addrlen < offsetof(struct sockaddr_un, sun_path) + 1) {
        errno = EINVAL;
        return -1;
    }
    const struct sockaddr_un *un = (const struct sockaddr_un *)addr;
    if (un->sun_family != AF_UNIX) {
        errno = EAFNOSUPPORT;
        return -1;
    }
    size_t max_path = addrlen - offsetof(struct sockaddr_un, sun_path);
    if (max_path > SRV_UNIX_PATH_MAX) {
        max_path = SRV_UNIX_PATH_MAX;
    }
    size_t i = 0;
    while (i < max_path && un->sun_path[i] != '\0') {
        path[i] = un->sun_path[i];
        i++;
    }
    if (i == 0 || i >= SRV_UNIX_PATH_MAX || (i == max_path && un->sun_path[i - 1] != '\0')) {
        errno = EINVAL;
        return -1;
    }
    path[i] = '\0';
    return 0;
}

static int apply_fd_socket_flags(int fd, uint64_t fd_flags, uint64_t descriptor_flags) {
    if ((fd_flags != 0 && srv_fcntl(fd, SRV_F_SETFL, fd_flags) < 0) ||
        (descriptor_flags != 0 && srv_fcntl(fd, SRV_F_SETFD, descriptor_flags) < 0)) {
        errno = EBADF;
        return -1;
    }
    return 0;
}

static int errno_from_net_error(long error) {
    switch (error) {
    case SRV_NETERR_NONE:
        return 0;
    case SRV_NETERR_REFUSED:
        return ECONNREFUSED;
    case SRV_NETERR_TIMEDOUT:
        return ETIMEDOUT;
    case SRV_NETERR_RESET:
        return ECONNRESET;
    case SRV_NETERR_INPROGRESS:
        return EINPROGRESS;
    case EINTR:
        return EINTR;
    default:
        return EIO;
    }
}

static int errno_from_blocking_result(long result, int fallback) {
    int dispatched = __posix_signal_dispatch_pending();
    if (result == SRV_ERR_AGAIN) {
        return EAGAIN;
    }
    if (result == SRV_ERR_INTR || dispatched != 0) {
        return EINTR;
    }
    return fallback;
}

static int interrupted_restartable(long result) {
    return result == SRV_ERR_INTR && __posix_signal_dispatch_pending_restartable();
}

static int socket_error_for_fd(int fd) {
    long result = srv_net_error(fd);
    if (result < 0) {
        return ENOTCONN;
    }
    return errno_from_net_error(result);
}

int __posix_socket_pending_error(int fd) { return socket_error_for_fd(fd); }

/* A missing syscall must never be represented as a successful option. */
static int ipv4_ttl_result(long result) {
    if (result >= 0) return (int)result;
    errno = (result == -1 || result == -ENOSYS || result == SRV_ERR_NOTSUP) ? ENOPROTOOPT : (int)-result;
    return -1;
}

static long ipv4_ttl_call(long op, long a, long b, long c, long d) {
    return srv_syscall5(SYS_NET_IPV4_TTL, op, a, b, c, d);
}

static int ipv4_ttl_option(int fd, struct posix_socket *socket, int set, int *value) {
    if (socket && socket->domain != AF_INET) { errno = ENOPROTOOPT; return -1; }
    if (set && (*value < -1 || *value == 0 || *value > 255)) { errno = EINVAL; return -1; }
    if (socket && socket->type == SOCK_STREAM && socket->listener_fd < 0) {
        if (set && socket->connecting) { errno = EALREADY; return -1; }
        uint64_t identity = __posix_event_capture_identity(fd);
        int available = ipv4_ttl_result(ipv4_ttl_call(SRV_NET_TTL_PROBE, 0, 0, 0, 0));
        if (available < 0) return -1;
        if (!identity || !__posix_event_identity_current(fd, identity)) { errno = EBADF; return -1; }
        if (socket->listener_fd >= 0 || (set && socket->connecting)) { errno = EALREADY; return -1; }
        if (set) socket->ipv4_ttl_preference = *value == -1 ? 0 : *value;
        else *value = socket->ipv4_ttl_preference ? socket->ipv4_ttl_preference : available;
        return 0;
    }
    int native_fd = socket ? socket->listener_fd : fd;
    long result = set ? ipv4_ttl_call(SRV_NET_TTL_SET, native_fd, *value == -1 ? 0 : *value, 0, 0)
                      : ipv4_ttl_call(SRV_NET_TTL_GET, native_fd, 0, 0, 0);
    int result_value = ipv4_ttl_result(result);
    if (result_value < 0) return -1;
    if (!set) *value = result_value;
    return 0;
}

/* The kernel owns this option on the native UDP endpoint, including aliases. */
static int udp_broadcast_option(int fd, struct posix_socket *socket, int set, int *value) {
    if (!socket && fd >= POSIX_SOCKET_BASE) { errno = EBADF; return -1; }
    if (socket && (socket->domain != AF_INET || socket->type != SOCK_DGRAM)) {
        errno = ENOPROTOOPT;
        return -1;
    }
    int native_fd = socket ? socket->listener_fd : fd;
    if (native_fd < 0) { errno = EBADF; return -1; }
    long result = srv_syscall5(SYS_NET_UDP_BROADCAST,
        set ? SRV_NET_BROADCAST_SET : SRV_NET_BROADCAST_GET,
        native_fd, set ? (*value != 0) : 0, 0, 0);
    if (result < 0) {
        errno = (result == -1 || result == -ENOSYS || result == SRV_ERR_NOTSUP)
            ? ENOPROTOOPT : (int)-result;
        return -1;
    }
    if (!set) *value = (int)result;
    return 0;
}

static int real_net_fd(int fd) {
    uint32_t ip = 0;
    uint16_t port = 0;
    return srv_net_sockname(fd, &ip, &port) == 0;
}

static void init_socket_options(struct posix_socket *socket) {
    socket->so_reuseaddr = 0;
    socket->so_rcvbuf = 32768;
    socket->so_sndbuf = 1400;
    socket->so_keepalive = 0;
    socket->tcp_nodelay = 0;
    socket->so_linger.l_onoff = 0;
    socket->so_linger.l_linger = 0;
}

static void init_real_options(struct real_socket_options *options) {
    memset(options, 0, sizeof(*options));
    options->used = 1;
    options->type = SOCK_STREAM;
    options->so_rcvbuf = 32768;
    options->so_sndbuf = 1400;
}

static struct real_socket_options *real_options_for_fd(int fd, int create) {
    if (fd < 0 || fd >= SRV_OPEN_MAX) return 0;
    if (real_option_slots[fd]) return real_option_slots[fd];
    if (!create) return 0;
    for (int i = 0; i < REAL_SOCKET_OPTIONS_MAX; i++) {
        if (!real_options[i].used) {
            init_real_options(&real_options[i]);
            real_option_slots[fd] = &real_options[i];
            return &real_options[i];
        }
    }
    return 0;
}

static void real_options_clear(int fd) {
    if (fd < 0 || fd >= SRV_OPEN_MAX || !real_option_slots[fd]) return;
    struct real_socket_options *options = real_option_slots[fd];
    real_option_slots[fd] = 0;
    for (int i = 0; i < SRV_OPEN_MAX; i++)
        if (real_option_slots[i] == options) return;
    memset(options, 0, sizeof(*options));
}

static int real_options_set_from_socket(int fd, const struct posix_socket *socket) {
    struct real_socket_options *options = real_options_for_fd(fd, 1);
    if (options == 0) {
        return -1;
    }
    options->domain = socket->domain;
    options->type = socket->type;
    options->so_reuseaddr = socket->so_reuseaddr;
    options->so_rcvbuf = socket->so_rcvbuf;
    options->so_sndbuf = socket->so_sndbuf;
    options->so_keepalive = socket->so_keepalive;
    options->tcp_nodelay = socket->tcp_nodelay;
    options->so_linger = socket->so_linger;
    return 0;
}

void __posix_socket_note_close(int fd) {
    real_options_clear(fd);
}

void __posix_socket_note_dup(int old_fd, int new_fd) {
    if (old_fd == new_fd) {
        return;
    }
    real_options_clear(new_fd);
    if (!real_net_fd(old_fd) || !real_net_fd(new_fd)) {
        return;
    }
    if (new_fd < 0 || new_fd >= SRV_OPEN_MAX) return;
    struct real_socket_options *source = real_options_for_fd(old_fd, 1);
    if (!source) return;
    real_option_slots[new_fd] = source;
}

static long socket_try_operation(int fd, uint64_t operation, void *buffer,
    size_t length, struct srv_socket_peer *peer, int *socket_error) {
    long result = srv_socket_try_io(fd, operation, buffer, length, peer);
    if (result < 0) {
        if (socket_error && (result == -1 || result == SRV_ERR_BADF))
            *socket_error = socket_error_for_fd(fd);
        int error = result == SRV_ERR_PIPE ? EPIPE : result == SRV_ERR_BADF ? EBADF :
            result == SRV_ERR_FAULT ? EFAULT : result == SRV_ERR_INVAL ? EINVAL :
            result == SRV_ERR_NOTSUP ? EOPNOTSUPP : EIO;
        if (result == SRV_ERR_PIPE || (operation == SRV_SOCKET_UDP_SEND && result == SRV_ERR_ACCES)) {
            (void)__posix_signal_dispatch_pending();
            errno = result == SRV_ERR_PIPE ? EPIPE : EACCES;
        } else {
            errno = errno_from_blocking_result(result, error);
        }
        return -1;
    }
    return result;
}

static long socket_stream_io(int fd, int native_fd, void *buffer, size_t length, int flags, int writing, int *socket_error) {
    if (flags & MSG_DONTWAIT) {
        long result = socket_try_operation(native_fd,
            writing ? SRV_SOCKET_SEND : (flags & MSG_PEEK) ? SRV_SOCKET_PEEK : SRV_SOCKET_RECV,
            buffer, length, 0, socket_error);
        /* Errors dispatch above; retain read/write's success checkpoint too,
         * without temporary flags to restore after a handler closes the FD. */
        if (result >= 0 && !(flags & MSG_PEEK)) {
            int error = errno;
            (void)__posix_signal_dispatch_pending();
            errno = error;
        }
        return result;
    }
    if (writing) return __posix_write_with_socket_error(fd, buffer, length, socket_error);
    if (!(flags & MSG_PEEK)) return __posix_read_with_socket_error(fd, buffer, length, socket_error);
    long result = srv_net_peek(native_fd, buffer, length);
    if (result < 0) {
        if (result == -1 || result == SRV_ERR_BADF) *socket_error = socket_error_for_fd(native_fd);
        errno = errno_from_blocking_result(result, EBADF);
        return -1;
    }
    return result;
}

static long udp_send_sys(int fd, uint32_t ip, uint16_t port, const void *buffer, size_t length, int flags) {
    if (flags & MSG_DONTWAIT) {
        struct srv_socket_peer peer = {.ip = ip, .port = port};
        return socket_try_operation(fd, SRV_SOCKET_UDP_SEND, (void *)buffer, length, &peer, 0);
    }
    long result = srv_net_udp_sendto(fd, ip, port, buffer, length);
    if (result < 0) {
        if (result == SRV_ERR_ACCES) {
            (void)__posix_signal_dispatch_pending();
            errno = EACCES;
        } else {
            errno = errno_from_blocking_result(result, EIO);
        }
        return -1;
    }
    return result;
}

static int socket_current(int fd, uint64_t generation, int native_fd) {
    struct posix_socket *socket = socket_at(fd);
    return socket != 0 && socket_generations[fd - POSIX_SOCKET_BASE] == generation &&
        socket->listener_fd == native_fd;
}

/* Retire a newly returned descriptor if its pseudo-socket closed while the
 * operation waited. Signal handlers must not redirect another retry either. */
static int socket_completion_current(int fd, uint64_t generation, int native_fd, long result) {
    if (socket_current(fd, generation, native_fd)) return 1;
    if (result >= 0) (void)srv_close((int)result);
    errno = EBADF;
    return 0;
}

/* A retired caller must release the shared in-flight state, but only if
 * the same description still exists after a signal handler ran. */
static int socket_connect_completion_current(int fd, uint64_t generation,
    int native_fd, long result, struct posix_socket *socket, uint64_t object_generation) {
    if (socket_completion_current(fd, generation, native_fd, result)) return 1;
    if (socket->used && socket_object_generations[socket - sockets] == object_generation &&
        socket->listener_fd == native_fd) {
        socket->connecting = 0;
    }
    return 0;
}

static long udp_recvfrom_sys(int fd,
    void *buffer,
    size_t length,
    uint32_t *remote_ip,
    uint16_t *remote_port,
    int dontwait) {
    struct posix_socket *socket = socket_at(fd);
    if (socket == 0 || socket->type != SOCK_DGRAM || socket->listener_fd < 0) {
        errno = EBADF;
        return -1;
    }
    uint64_t generation = socket_generations[fd - POSIX_SOCKET_BASE];
    int native_fd = socket->listener_fd;
    int connected = socket->connected;
    uint32_t peer_ip = socket->peer_ip;
    uint16_t peer_port = socket->peer_port;

    long result;
    for (;;) {
        if (dontwait) {
            struct srv_socket_peer peer = {0};
            result = srv_socket_try_io(native_fd, SRV_SOCKET_UDP_RECV, buffer, length, &peer);
            if (result >= 0) { *remote_ip = peer.ip; *remote_port = peer.port; }
        } else {
            result = srv_net_udp_recvfrom(native_fd, buffer, length, remote_ip, remote_port);
        }
        if (!socket_current(fd, generation, native_fd)) {
            errno = EBADF;
            return -1; /* Never restore flags or retry on a replacement FD. */
        }
        if (result == SRV_ERR_INTR && !dontwait) {
            int restart = interrupted_restartable(result);
            if (!socket_current(fd, generation, native_fd)) {
                errno = EBADF;
                return -1;
            }
            if (restart) {
                continue;
            }
        }
        if (result >= 0 && connected && (*remote_ip != peer_ip || *remote_port != peer_port)) {
            continue;
        }
        break;
    }
    if (result < 0) {
        int error = errno_from_blocking_result(result, EIO);
        errno = socket_current(fd, generation, native_fd) ? error : EBADF;
        return -1;
    }
    return result;
}

int __posix_socket_is_pseudo(int fd) {
    return socket_at(fd) != 0;
}

int __posix_socket_dup(int fd) {
    struct posix_socket *source = socket_at(fd);
    if (source == 0) {
        errno = EBADF;
        return -1;
    }
    for (int i = 0; i < POSIX_SOCKET_MAX; i++) {
        if (socket_slots[i] || socket_generations[i] == UINT64_MAX) continue;
        socket_slots[i] = source;
        socket_generations[i]++;
        socket_descriptor_flags[i] = 0;
        if (socket_sync_backing_flags(source) < 0) { socket_slots[i] = 0; return -1; }
        return POSIX_SOCKET_BASE + i;
    }
    errno = EMFILE;
    return -1;
}

int __posix_socket_poll_fd(int fd) {
    struct posix_socket *socket = socket_at(fd);
    if (socket == 0) {
        return fd;
    }
    if (socket_trace_enabled()) {
        fprintf(stderr,
            "srvros-socket: poll-fd pseudo=%d real=%d connecting=%d connected=%d listening=%d\n",
            fd,
            socket->listener_fd,
            socket->connecting,
            socket->connected,
            socket->listening);
    }
    return socket->listener_fd;
}

int __posix_socket_real_fd(int fd) {
    return __posix_socket_poll_fd(fd);
}

void __posix_socket_poll_prepare(int fd,struct posix_socket_poll_snapshot *out) {
    *out=(struct posix_socket_poll_snapshot){.fd=fd,.native_fd=-1};
    struct posix_socket *socket=socket_at(fd);
    if(!socket)return;
    out->object=socket;out->native_fd=socket->listener_fd;
    out->descriptor_generation=socket_generations[fd-POSIX_SOCKET_BASE];
    out->object_generation=socket_object_generations[socket-sockets];
    out->connecting=socket->type==SOCK_STREAM && socket->connecting && socket->listener_fd>=0;
    if(out->connecting)out->error=socket_error_for_fd(socket->listener_fd);
}
short __posix_socket_poll_commit(int fd,short requested,short revents,const struct posix_socket_poll_snapshot *saved) {
    if(!saved || saved->fd!=fd)return POLLNVAL;
    struct posix_socket *socket=socket_at(fd);
    if(!saved->object)return socket?POLLNVAL:revents;
    if(socket!=saved->object || !socket ||
        socket_generations[fd-POSIX_SOCKET_BASE]!=saved->descriptor_generation ||
        socket_object_generations[socket-sockets]!=saved->object_generation || socket->listener_fd!=saved->native_fd)return POLLNVAL;
    if(saved->connecting && socket->connecting) {
        if(!saved->error) {
            socket->connecting=0;socket->connected=1;
            if(requested&POLLOUT)revents|=POLLOUT;
        } else if(saved->error!=EINPROGRESS) {
            socket->connecting=0;socket->connected=0;revents|=POLLERR;
        }
    }
    return revents;
}
short __posix_socket_poll_update(int fd, short requested, short current_revents) {
    struct posix_socket *socket = socket_at(fd);
    if (socket == 0 || socket->listener_fd < 0) {
        return current_revents;
    }
    if (socket->type == SOCK_STREAM && socket->connecting) {
        int error = socket_error_for_fd(socket->listener_fd);
        if (socket_trace_enabled()) {
            fprintf(stderr,
                "srvros-socket: poll-update pseudo=%d real=%d requested=0x%x revents=0x%x error=%d\n",
                fd,
                socket->listener_fd,
                (unsigned int)requested,
                (unsigned int)current_revents,
                error);
        }
        if (error == 0) {
            socket->connecting = 0;
            socket->connected = 1;
            if ((requested & POLLOUT) != 0) {
                current_revents |= POLLOUT;
            }
        } else if (error != EINPROGRESS) {
            socket->connecting = 0;
            socket->connected = 0;
            current_revents |= POLLERR;
        }
    }
    return current_revents;
}

int __posix_socket_fcntl(int fd, int command, uint64_t flags) {
    struct posix_socket *socket = socket_at(fd);
    if (socket == 0) {
        errno = EBADF;
        return -1;
    }
    if (command == SRV_F_GETFD) {
        return (int)socket_descriptor_flags[fd - POSIX_SOCKET_BASE];
    }
    if (command == SRV_F_SETFD) {
        uint64_t old = socket_descriptor_flags[fd - POSIX_SOCKET_BASE];
        socket_descriptor_flags[fd - POSIX_SOCKET_BASE] = flags & SRV_FD_CLOEXEC;
        if (socket_sync_backing_flags(socket) < 0) {
            socket_descriptor_flags[fd - POSIX_SOCKET_BASE] = old;
            return -1;
        }
        return 0;
    }
    if (command == SRV_F_GETFL) {
        if (socket->listener_fd >= 0) {
            long result = srv_fcntl(socket->listener_fd, command, 0);
            if (result >= 0) {
                socket->fd_flags = (uint64_t)result;
            }
        }
        return (int)socket->fd_flags;
    }
    if (command == SRV_F_SETFL) {
        if (socket->listener_fd < 0) {
            socket->fd_flags = flags;
            return 0;
        }
    } else if (socket->listener_fd < 0) {
        errno = EBADF;
        return -1;
    }
    long result = srv_fcntl(socket->listener_fd, command, flags);
    if (result < 0) {
        errno = EBADF;
        return -1;
    }
    if (command == SRV_F_SETFL) socket->fd_flags = flags;
    return (int)result;
}

int __posix_socket_close(int fd) {
    struct posix_socket *socket = socket_at(fd);
    if (socket == 0) {
        errno = EBADF;
        return -1;
    }
    int slot = fd - POSIX_SOCKET_BASE;
    uint64_t descriptor_flags = socket_descriptor_flags[slot];
    socket_slots[slot] = 0;
    socket_descriptor_flags[slot] = 0;
    for (int i = 0; i < POSIX_SOCKET_MAX; i++) {
        if (socket_slots[i] == socket) {
            if (socket_sync_backing_flags(socket) < 0) {
                socket_slots[slot] = socket;
                socket_descriptor_flags[slot] = descriptor_flags;
                return -1;
            }
            return 0;
        }
    }
    if (socket->listener_fd >= 0) {
        real_options_clear(socket->listener_fd);
        (void)srv_close(socket->listener_fd);
    }
    memset(socket, 0, sizeof(*socket));
    socket->listener_fd = -1;
    return 0;
}

int socket(int domain, int type, int protocol) {
    int flags = type & (SOCK_NONBLOCK | SOCK_CLOEXEC);
    int base_type = type & ~(SOCK_NONBLOCK | SOCK_CLOEXEC);
    if (domain != AF_INET && domain != AF_INET6 && domain != AF_UNIX) {
        errno = EAFNOSUPPORT;
        return -1;
    }
    if (base_type != SOCK_STREAM && base_type != SOCK_DGRAM) {
        errno = EPROTONOSUPPORT;
        return -1;
    }
    if (domain == AF_UNIX && (base_type != SOCK_STREAM || protocol != 0)) {
        errno = EPROTONOSUPPORT;
        return -1;
    }
    if (domain != AF_UNIX && protocol != 0 &&
        ((base_type == SOCK_STREAM && protocol != IPPROTO_TCP) ||
            (base_type == SOCK_DGRAM && protocol != IPPROTO_UDP))) {
        errno = EPROTONOSUPPORT;
        return -1;
    }
    for (int i = 0; i < POSIX_SOCKET_MAX; i++) {
        if (!socket_slots[i] && socket_generations[i] != UINT64_MAX) {
            int object = -1;
            for (int j = 0; j < POSIX_SOCKET_MAX; j++)
                if (!sockets[j].used && socket_object_generations[j] != UINT64_MAX) { object = j; break; }
            if (object < 0) { errno = EMFILE; return -1; }
            long udp_fd = -1;
            if (domain != AF_UNIX && base_type == SOCK_DGRAM) {
                udp_fd = srv_net_udp_open();
                if (udp_fd >= 0 && domain == AF_INET6 &&
                    srv_syscall3(SYS_NET_IPV6, SRV_IP6_UDP, udp_fd, 0) < 0) {
                    srv_close(udp_fd);
                    errno = EAFNOSUPPORT;
                    return -1;
                }
                if (udp_fd < 0) {
                    errno = EMFILE;
                    return -1;
                }
            }
            socket_generations[i]++;
            socket_object_generations[object]++;
            socket_slots[i] = &sockets[object];
            sockets[object].used = 1;
            sockets[object].domain = domain;
            sockets[object].v6only = 0;
            sockets[object].multicast_if = 0;
            sockets[object].type = base_type;
            sockets[object].protocol = protocol;
            sockets[object].port = 0;
            sockets[object].bind_ip = INADDR_ANY;
            sockets[object].loopback = 0;
            sockets[object].listener_fd = (int)udp_fd;
            sockets[object].peer_ip = 0;
            sockets[object].peer_port = 0;
            sockets[object].connected = 0;
            sockets[object].connecting = 0;
            sockets[object].listening = 0;
            sockets[object].shutdown_read = 0;
            sockets[object].shutdown_write = 0;
            init_socket_options(&sockets[object]);
            sockets[object].fd_flags = (flags & SOCK_NONBLOCK) != 0 ? SRV_FD_NONBLOCK : 0;
            socket_descriptor_flags[i] = (flags & SOCK_CLOEXEC) != 0 ? SRV_FD_CLOEXEC : 0;
            if (udp_fd >= 0 && apply_fd_socket_flags((int)udp_fd, sockets[object].fd_flags, socket_descriptor_flags[i]) < 0) {
                (void)srv_close((int)udp_fd); socket_slots[i] = 0; memset(&sockets[object], 0, sizeof(sockets[object])); return -1;
            }
            return POSIX_SOCKET_BASE + i;
        }
    }
    errno = EMFILE;
    return -1;
}

/* Native packet identity lives on the kernel descriptor, including after dup,
 * exec and descriptor passing.  Do not cache it in a libc descriptor slot. */
static int native_seqpacket(int fd) {
    int saved_errno = errno;
    long flags = srv_fcntl(fd, SRV_F_GETFL, 0);
    errno = saved_errno;
    return flags >= 0 && ((uint64_t)flags & SRV_FD_SEQPACKET) != 0;
}

int socketpair(int domain, int type, int protocol, int fds[2]) {
    int flags = type & (SOCK_NONBLOCK | SOCK_CLOEXEC);
    int base_type = type & ~(SOCK_NONBLOCK | SOCK_CLOEXEC);
    if (fds == 0) {
        errno = EFAULT;
        return -1;
    }
    if (domain != AF_UNIX) {
        errno = EAFNOSUPPORT;
        return -1;
    }
    if ((base_type != SOCK_STREAM && base_type != SOCK_SEQPACKET) || protocol != 0) {
        errno = EPROTONOSUPPORT;
        return -1;
    }
    uint64_t native_flags=((flags&SOCK_NONBLOCK)?SRV_FD_NONBLOCK:0)|((flags&SOCK_CLOEXEC)?SRV_FD_CLOEXEC:0);
    if (base_type == SOCK_SEQPACKET) native_flags |= SRV_FD_SEQPACKET;
    long result=srv_pipe_pair_flags(fds,native_flags);
    if(result<0) {
        errno = base_type == SOCK_SEQPACKET && (result == SRV_ERR_INVAL || result == -ENOSYS)
            ? EPROTONOSUPPORT : (result == -1 ? EIO : (int)-result);
        return -1;
    }
    return 0;
}

int bind(int fd, const struct sockaddr *addr, socklen_t addrlen) {
    struct posix_socket *socket = socket_at(fd);
    if (socket == 0 || addr == 0) {
        errno = EINVAL;
        return -1;
    }
    if (socket->domain == AF_UNIX) {
        char path[SRV_UNIX_PATH_MAX];
        if (sockaddr_un_path(addr, addrlen, path) < 0) {
            return -1;
        }
        if (socket->listener_fd >= 0) {
            errno = EINVAL;
            return -1;
        }
        long listener = srv_unix_bind(path);
        if (listener < 0) {
            errno = EADDRINUSE;
            return -1;
        }
        if (apply_fd_socket_flags((int)listener, socket->fd_flags, socket_backing_flags(socket)) < 0) {
            (void)srv_close((int)listener);
            return -1;
        }
        socket->listener_fd = (int)listener;
        /* sockaddr_un_path validated the same capacity and supplied the NUL. */
        memcpy(socket->unix_path, path, strlen(path) + 1);
        return 0;
    }
    uint32_t ip;
    uint16_t port;
    if(endpoint(socket,addr,addrlen,&ip,&port,1)<0) return -1;
    if(socket->type==SOCK_DGRAM && socket->domain==AF_INET6) {
        unsigned mode=ip==SRV_IP6_LOOP ? SRV_UDP6_LOOP : (ip&~SRV_IP6_ALT)==SRV_IP6_LINK ? SRV_UDP6_LINK :
                      SRV_IP6_KEY(ip) ? SRV_BIND_V6_PREFIX : socket->v6only ? SRV_UDP6_ONLY : 0;
        if(SRV_IP6_SECOND(ip)) mode|=SRV_BIND_ALT;
        if(srv_syscall3(SYS_NET_IPV6,SRV_IP6_UDP,socket->listener_fd,mode)<0) { errno=EINVAL;return -1; }
    }
    if (socket->type == SOCK_DGRAM) {
        if(socket->domain==AF_INET && ip && ip!=INADDR_LOOPBACK && !IN_MULTICAST(ip) &&
           ip!=UINT32_MAX && srv_syscall3(SYS_NET_IPV6,SRV_IP4_BIND,socket->listener_fd,ip)<0) {
            errno=EADDRNOTAVAIL;return -1;
        }
        long result = socket->listener_fd < 0 ? -1 : srv_net_udp_bind(socket->listener_fd, port);
        if (result < 0) {
            errno = result == SRV_ERR_ACCES ? EACCES : EADDRINUSE;
            return -1;
        }
    }
    if (socket->type == SOCK_STREAM) {
        if ((ip >> 24) == 127 && ip != INADDR_LOOPBACK && !SRV_IP6_KEY(ip)) {
            errno = EINVAL;
            return -1;
        }
        socket->loopback = ip == INADDR_LOOPBACK || ip == SRV_IP6_LOOP;
    }
    socket->port = port;
    socket->bind_ip = ip;
    return 0;
}

int listen(int fd, int backlog) {
    struct posix_socket *socket = socket_at(fd);
    if (socket == 0 || socket->type != SOCK_STREAM) {
        errno = EINVAL;
        return -1;
    }
    if (socket->domain == AF_UNIX) {
        if (socket->listener_fd < 0) {
            errno = EINVAL;
            return -1;
        }
        if (srv_unix_listen(socket->listener_fd, backlog < 0 ? 0 : (size_t)backlog) < 0) {
            errno = EINVAL;
            return -1;
        }
        socket->listening = 1;
        return 0;
    }
    /* A zero port delegates allocation to the kernel at listen time. */
    if (socket->listener_fd >= 0 && !socket->listening) {
        errno = EISCONN;
        return -1;
    }
    if (socket->listener_fd >= 0) {
        return 0;
    }
    if (socket->connecting) { errno = EALREADY; return -1; }
    uint64_t generation = socket_generations[fd - POSIX_SOCKET_BASE];
    uint64_t object_generation = socket_object_generations[socket - sockets];
    socket->connecting = 1;
    int ttl = socket->ipv4_ttl_preference;
    int scoped = socket->loopback;
    if(socket->domain==AF_INET6 && (!socket->bind_ip || SRV_IP6_KEY(socket->bind_ip)))
        scoped = (socket->bind_ip&~SRV_IP6_ALT)==SRV_IP6_LINK ? SRV_LISTEN_V6_LINK :
                 socket->loopback ? SRV_LISTEN_V6_LOOP :
                 socket->bind_ip ? SRV_BIND_V6_PREFIX : socket->v6only ? SRV_LISTEN_V6 : SRV_LISTEN_DUAL;
    if(SRV_IP6_SECOND(socket->bind_ip)) scoped|=SRV_BIND_ALT;
    if(socket->domain==AF_INET && !socket->loopback && socket->bind_ip) {
        struct srv_alt_ipv4 alt;
        if(secondary_ipv4(&alt))
            scoped=htonl(socket->bind_ip)==alt.address?SRV_LISTEN_V4_SECOND:SRV_LISTEN_V4_PRIMARY;
    }
    long listener = ipv4_ttl_call(SRV_NET_TTL_LISTEN_NEW, socket->port, ttl, scoped, 0);
    if (!socket_connect_completion_current(fd, generation, -1, listener, socket, object_generation)) return -1;
    socket->connecting = 0;
    if (listener < 0) return ipv4_ttl_result(listener);
    socket->listener_fd = (int)listener;
    if (socket->fd_flags != 0 && srv_fcntl(socket->listener_fd, SRV_F_SETFL, socket->fd_flags) < 0) {
        (void)srv_close(socket->listener_fd);
        socket->listener_fd = -1;
        errno = EBADF;
        return -1;
    }
    if (socket_sync_backing_flags(socket) < 0) {
        (void)srv_close(socket->listener_fd); socket->listener_fd = -1; return -1;
    }
    socket->listening = 1;
    return 0;
}

static int accept_with_flags(int fd, struct sockaddr *addr, socklen_t *addrlen, int flags) {
    struct posix_socket *socket = socket_at(fd);
    uint64_t length = 0;
    if ((flags & ~(SOCK_NONBLOCK | SOCK_CLOEXEC)) != 0) {
        errno = EINVAL;
        return -1;
    }
    if (socket == 0 && real_net_fd(fd)) {
        if (addr != 0 && (addrlen == 0 || *addrlen < sizeof(struct sockaddr_in))) {
            errno = EINVAL;
            return -1;
        }
        struct real_socket_options saved_options = {0};
        struct real_socket_options *options = real_options_for_fd(fd, 0);
        if (options) saved_options = *options;
        long held = srv_fcntl(fd, SRV_F_DUPFD_CLOEXEC, 0);
        if (held < 0) {
            errno = held == SRV_ERR_MFILE ? EMFILE : held == SRV_ERR_NOMEM ? ENOMEM : EBADF;
            return -1;
        }
        long connection;
        do {
            connection = srv_net_accept((int)held, 0, 0, &length);
        } while (interrupted_restartable(connection));
        (void)srv_close((int)held);
        if (connection < 0) {
            errno = errno_from_blocking_result(connection, EIO);
            return -1;
        }
        uint64_t fd_flags = (flags & SOCK_NONBLOCK) != 0 ? SRV_FD_NONBLOCK : 0;
        uint64_t descriptor_flags = (flags & SOCK_CLOEXEC) != 0 ? SRV_FD_CLOEXEC : 0;
        if ((fd_flags != 0 && srv_fcntl((int)connection, SRV_F_SETFL, fd_flags) < 0) ||
            (descriptor_flags != 0 && srv_fcntl((int)connection, SRV_F_SETFD, descriptor_flags) < 0)) {
            (void)srv_close((int)connection);
            errno = EBADF;
            return -1;
        }
        if (saved_options.used) {
            struct real_socket_options *accepted_options = real_options_for_fd((int)connection, 1);
            if (accepted_options != 0) {
                *accepted_options = saved_options;
            }
        }
        if (addr != 0 && addrlen != 0) {
            uint32_t peer_ip = 0;
            uint16_t peer_port = 0;
            if (srv_net_peername((int)connection, &peer_ip, &peer_port) == 0) {
                (void)fill_endpoint(saved_options.domain,peer_ip, peer_port, addr, addrlen);
            }
        }
        return (int)connection;
    }
    if (socket == 0 || socket->type != SOCK_STREAM || socket->listener_fd < 0) {
        errno = EBADF;
        return -1;
    }
    uint64_t generation = socket_generations[fd - POSIX_SOCKET_BASE];
    int native_fd = socket->listener_fd;
    struct posix_socket options = *socket;
    if (socket->domain == AF_UNIX) {
        if (addr != 0 && (addrlen == 0 || *addrlen < sizeof(struct sockaddr_un))) {
            errno = EINVAL;
            return -1;
        }
        long connection;
        for (;;) {
            connection = srv_unix_accept(native_fd);
            if (!socket_completion_current(fd, generation, native_fd, connection)) return -1;
            int retry = interrupted_restartable(connection);
            if (!socket_completion_current(fd, generation, native_fd, connection)) return -1;
            if (!retry) break;
        }
        if (connection < 0) {
            errno = errno_from_blocking_result(connection, EIO);
            return -1;
        }
        uint64_t fd_flags = (flags & SOCK_NONBLOCK) != 0 ? SRV_FD_NONBLOCK : 0;
        uint64_t descriptor_flags = (flags & SOCK_CLOEXEC) != 0 ? SRV_FD_CLOEXEC : 0;
        if (apply_fd_socket_flags((int)connection, fd_flags, descriptor_flags) < 0) {
            (void)srv_close((int)connection);
            return -1;
        }
        if (addr != 0 && addrlen != 0) {
            (void)fill_sockaddr_un("", addr, addrlen);
        }
        return (int)connection;
    }
    if (addr != 0 && (addrlen == 0 || *addrlen < sizeof(struct sockaddr_in))) {
        errno = EINVAL;
        return -1;
    }
    long connection;
    for (;;) {
        connection = srv_net_accept(native_fd, 0, 0, &length);
        if (!socket_completion_current(fd, generation, native_fd, connection)) return -1;
        int retry = interrupted_restartable(connection);
        if (!socket_completion_current(fd, generation, native_fd, connection)) return -1;
        if (!retry) break;
    }
    if (connection < 0) {
        errno = errno_from_blocking_result(connection, EIO);
        return -1;
    }
    uint64_t fd_flags = (flags & SOCK_NONBLOCK) != 0 ? SRV_FD_NONBLOCK : 0;
    uint64_t descriptor_flags = (flags & SOCK_CLOEXEC) != 0 ? SRV_FD_CLOEXEC : 0;
    if ((fd_flags != 0 && srv_fcntl((int)connection, SRV_F_SETFL, fd_flags) < 0) ||
        (descriptor_flags != 0 && srv_fcntl((int)connection, SRV_F_SETFD, descriptor_flags) < 0) ||
        real_options_set_from_socket((int)connection, &options) < 0) {
        (void)srv_close((int)connection);
        errno = EBADF;
        return -1;
    }
    if (addr != 0 && addrlen != 0) {
        uint32_t peer_ip = 0;
        uint16_t peer_port = 0;
        if (srv_net_peername((int)connection, &peer_ip, &peer_port) == 0) {
            (void)fill_endpoint(options.domain,peer_ip, peer_port, addr, addrlen);
        }
    }
    return (int)connection;
}

int accept(int fd, struct sockaddr *addr, socklen_t *addrlen) {
    return accept_with_flags(fd, addr, addrlen, 0);
}

int accept4(int fd, struct sockaddr *addr, socklen_t *addrlen, int flags) {
    return accept_with_flags(fd, addr, addrlen, flags);
}

int connect(int fd, const struct sockaddr *addr, socklen_t addrlen) {
    struct posix_socket *socket = socket_at(fd);
    if (socket == 0 || addr == 0) {
        errno = EINVAL;
        return -1;
    }
    uint64_t generation = socket_generations[fd - POSIX_SOCKET_BASE];
    uint64_t object_generation = socket_object_generations[socket - sockets];
    int native_fd = socket->listener_fd;
    if (socket->type == SOCK_STREAM && socket->listening) {
        errno = EISCONN;
        return -1;
    }
    if (socket->type == SOCK_STREAM && socket->connecting) {
        errno = EALREADY;
        return -1;
    }
    if (socket->type == SOCK_STREAM && socket->connected) {
        errno = EISCONN;
        return -1;
    }

    if (socket->domain == AF_UNIX) {
        char path[SRV_UNIX_PATH_MAX];
        if (sockaddr_un_path(addr, addrlen, path) < 0) {
            return -1;
        }
        socket->connecting = 1;
        long connection = srv_unix_connect(path);
        if (!socket_connect_completion_current(fd, generation, native_fd, connection,
                socket, object_generation)) return -1;
        socket->connecting = 0;
        if (connection < 0) {
            errno = connection == SRV_ERR_AGAIN ? EAGAIN : ECONNREFUSED;
            return -1;
        }
        if (apply_fd_socket_flags((int)connection, socket->fd_flags, socket_backing_flags(socket)) < 0) {
            (void)srv_close((int)connection);
            return -1;
        }
        socket->listener_fd = (int)connection;
        socket->connected = 1;
        /* sockaddr_un_path validated the same capacity and supplied the NUL. */
        memcpy(socket->unix_path, path, strlen(path) + 1);
        return 0;
    }

    if (addrlen < sizeof(struct sockaddr_in)) {
        errno = EINVAL;
        return -1;
    }

    uint32_t remote_ip;
    uint16_t port;
    if(endpoint(socket,addr,addrlen,&remote_ip,&port,0)<0) return -1;
    if (port == 0 || remote_ip == INADDR_ANY) {
        errno = EINVAL;
        return -1;
    }

    if (socket->type == SOCK_DGRAM) {
        socket->peer_ip = remote_ip;
        socket->peer_port = port;
        socket->connected = 1;
        return 0;
    }

    uint64_t connect_flags = socket->fd_flags & SRV_FD_NONBLOCK;
    long connection;
    socket->connecting = 1;
    int ttl_preference = socket->ipv4_ttl_preference;
    for (;;) {
        connection = ttl_preference
            ? ipv4_ttl_call(SRV_NET_TTL_CONNECT, remote_ip, port, connect_flags, ttl_preference)
            : srv_net_connect(remote_ip, port, connect_flags);
        if (!socket_connect_completion_current(fd, generation, native_fd, connection,
                socket, object_generation)) return -1;
        int retry = (connect_flags & SRV_FD_NONBLOCK) == 0 && interrupted_restartable(connection);
        if (!socket_connect_completion_current(fd, generation, native_fd, connection,
                socket, object_generation)) return -1;
        if (!retry) break;
    }
    socket->connecting = 0;
    if (socket_trace_enabled()) {
        fprintf(stderr,
            "srvros-socket: connect pseudo=%d target=%u.%u.%u.%u:%u flags=0x%llx result=%ld\n",
            fd,
            (unsigned int)((remote_ip >> 24) & 0xffu),
            (unsigned int)((remote_ip >> 16) & 0xffu),
            (unsigned int)((remote_ip >> 8) & 0xffu),
            (unsigned int)(remote_ip & 0xffu),
            port,
            (unsigned long long)connect_flags,
            connection);
    }
    if (!socket_completion_current(fd, generation, native_fd, connection)) return -1;
    if (connection < 0) {
        (void)__posix_signal_dispatch_pending();
        if (ttl_preference && connection == SRV_ERR_MFILE) errno = EMFILE;
        else if (ttl_preference && (connection == -1 || connection == -ENOSYS)) errno = ENOPROTOOPT;
        else errno = errno_from_net_error(-connection);
        return -1;
    }
    socket->listener_fd = (int)connection;

    if (socket->fd_flags != 0 && srv_fcntl(socket->listener_fd, SRV_F_SETFL, socket->fd_flags) < 0) {
        (void)srv_close(socket->listener_fd);
        socket->listener_fd = -1;
        errno = EBADF;
        return -1;
    }

    if (socket_sync_backing_flags(socket) < 0) {
        (void)srv_close(socket->listener_fd); socket->listener_fd = -1; return -1;
    }

    if ((socket->fd_flags & SRV_FD_NONBLOCK) != 0) {
        socket->connecting = 1;
        if (socket_trace_enabled()) {
            fprintf(stderr,
                "srvros-socket: connect-in-progress pseudo=%d real=%d\n",
                fd,
                socket->listener_fd);
        }
        errno = EINPROGRESS;
        return -1;
    }
    socket->connected = 1;
    socket->connecting = 0;
    return 0;
}

int getsockname(int fd, struct sockaddr *addr, socklen_t *addrlen) {
    uint32_t ip = INADDR_ANY;
    uint16_t port = 0;
    struct posix_socket *socket = socket_at(fd);
    if (socket != 0) {
        if (socket->domain == AF_UNIX) {
            return fill_sockaddr_un(socket->unix_path, addr, addrlen);
        }
        if (socket->listener_fd >= 0) {
            if (srv_net_sockname(socket->listener_fd, &ip, &port) < 0) {
                errno = EINVAL;
                return -1;
            }
        } else {
            port = socket->port;
        }
        /* The native name reports the outgoing interface. An unconnected
         * socket retains its bind address, including the wildcard. */
        if (!socket->connected) ip = socket->bind_ip;
        return fill_endpoint(socket->domain,ip, port, addr, addrlen);
    }

    if (native_seqpacket(fd)) return fill_sockaddr_un(0, addr, addrlen);
    if (srv_net_sockname(fd, &ip, &port) < 0) {
        errno = EBADF;
        return -1;
    }
    struct real_socket_options *options=real_options_for_fd(fd,0);
    return fill_endpoint(options?options->domain:AF_INET,ip,port,addr,addrlen);
}

int getpeername(int fd, struct sockaddr *addr, socklen_t *addrlen) {
    uint32_t ip = 0;
    uint16_t port = 0;
    struct posix_socket *socket = socket_at(fd);
    if (socket != 0) {
        if (socket->domain == AF_UNIX) {
            if (socket->listener_fd < 0 || (!socket->connected && !socket->listening)) {
                errno = ENOTCONN;
                return -1;
            }
            return fill_sockaddr_un(socket->unix_path, addr, addrlen);
        }
        if (socket->type == SOCK_DGRAM) {
            if (!socket->connected) {
                errno = ENOTCONN;
                return -1;
            }
            return fill_endpoint(socket->domain,socket->peer_ip, socket->peer_port, addr, addrlen);
        }
        if (socket->listener_fd < 0 || srv_net_peername(socket->listener_fd, &ip, &port) < 0) {
            errno = ENOTCONN;
            return -1;
        }
        return fill_endpoint(socket->domain,ip, port, addr, addrlen);
    }

    if (native_seqpacket(fd)) return fill_sockaddr_un(0, addr, addrlen);
    if (srv_net_peername(fd, &ip, &port) < 0) {
        errno = ENOTCONN;
        return -1;
    }
    struct real_socket_options *options=real_options_for_fd(fd,0);
    return fill_endpoint(options?options->domain:AF_INET,ip,port,addr,addrlen);
}

int shutdown(int fd, int how) {
    if (how != SHUT_RD && how != SHUT_WR && how != SHUT_RDWR) {
        errno = EINVAL;
        return -1;
    }
    struct posix_socket *socket = socket_at(fd);
    if (socket != 0) {
        if (socket->type == SOCK_DGRAM && !socket->connected) {
            errno = ENOTCONN;
            return -1;
        }
        if (socket->type == SOCK_STREAM && socket->listener_fd < 0) {
            errno = ENOTCONN;
            return -1;
        }
        if (how == SHUT_RD || how == SHUT_RDWR) {
            socket->shutdown_read = 1;
        }
        if (how == SHUT_WR || how == SHUT_RDWR) {
            socket->shutdown_write = 1;
        }
        if (socket->domain == AF_UNIX) {
            return 0;
        }
        if (socket->type == SOCK_STREAM && srv_net_shutdown(socket->listener_fd, how) < 0) {
            errno = ENOTCONN;
            return -1;
        }
        return 0;
    }
    if (native_seqpacket(fd)) { errno = EOPNOTSUPP; return -1; }
    if (srv_net_shutdown(fd, how) < 0) {
        errno = EBADF;
        return -1;
    }
    return 0;
}

ssize_t send(int fd, const void *buffer, size_t length, int flags) {
    if ((flags & ~(MSG_DONTWAIT | MSG_NOSIGNAL)) != 0) {
        errno = EINVAL;
        return -1;
    }
    struct posix_socket *socket = socket_at(fd);
    if (socket != 0 && socket->shutdown_write) {
        errno = EPIPE;
        return -1;
    }
    if (socket != 0 && socket->type == SOCK_DGRAM) {
        if (!socket->connected) {
            errno = ENOTCONN;
            return -1;
        }
        return udp_send_sys(socket->listener_fd, socket->peer_ip, socket->peer_port, buffer, length, flags);
    }
    if (!socket && native_seqpacket(fd)) {
        struct iovec iov = { .iov_base = (void *)buffer, .iov_len = length };
        struct msghdr message = { .msg_iov = &iov, .msg_iovlen = 1 };
        return sendmsg(fd, &message, flags);
    }
    int real_fd = socket != 0 ? socket->listener_fd : fd;
    int error = 0;
    long result = socket_stream_io(fd, real_fd, (void *)buffer, length, flags, 1, &error);
    /* The native error was captured before any signal handler could reuse fd. */
    if (result < 0 && (errno == EBADF || errno == EIO)) {
        if (error == EINPROGRESS) errno = EALREADY;
        else if (error != 0 && error != ENOTCONN) errno = error;
    }
    return result;
}

ssize_t recv(int fd, void *buffer, size_t length, int flags) {
    if ((flags & ~(MSG_DONTWAIT | MSG_NOSIGNAL | MSG_PEEK)) != 0) {
        errno = EINVAL;
        return -1;
    }
    struct posix_socket *socket = socket_at(fd);
    if (socket != 0 && socket->shutdown_read) {
        return 0;
    }
    if (socket != 0 && socket->type == SOCK_DGRAM) {
        if ((flags & MSG_PEEK) != 0) {
            errno = ENOSYS;
            return -1;
        }
        uint32_t remote_ip = 0;
        uint16_t remote_port = 0;
        return udp_recvfrom_sys(fd, buffer, length, &remote_ip, &remote_port,
            (flags & MSG_DONTWAIT) != 0);
    }
    if (!socket && native_seqpacket(fd)) {
        struct iovec iov = { .iov_base = buffer, .iov_len = length };
        struct msghdr message = { .msg_iov = &iov, .msg_iovlen = 1 };
        return recvmsg(fd, &message, flags);
    }
    int real_fd = socket != 0 ? socket->listener_fd : fd;
    int error = 0;
    long result = socket_stream_io(fd, real_fd, buffer, length, flags, 0, &error);
    /* The native error was captured before any signal handler could reuse fd. */
    if (result < 0 && (errno == EBADF || errno == EIO)) {
        if (error == EINPROGRESS) errno = EALREADY;
        else if (error != 0 && error != ENOTCONN) errno = error;
    }
    return result;
}

static int message_iov_valid(const struct msghdr *message) {
    if (message == 0 ||
        message->msg_iovlen > IOV_MAX ||
        (message->msg_iov == 0 && message->msg_iovlen != 0)) {
        errno = EINVAL;
        return 0;
    }
    for (size_t i = 0; i < message->msg_iovlen; i++) {
        if (message->msg_iov[i].iov_base == 0 && message->msg_iov[i].iov_len != 0) {
            errno = EINVAL;
            return 0;
        }
    }
    if (message->msg_control == 0 && message->msg_controllen != 0) {
        errno = EINVAL;
        return 0;
    }
    return 1;
}

static int message_rights_capacity(const struct msghdr *message) {
    if (message->msg_control == 0 || message->msg_controllen < CMSG_LEN(0)) {
        return 0;
    }
    size_t payload_capacity = message->msg_controllen - CMSG_LEN(0);
    size_t fd_capacity = payload_capacity / sizeof(int);
    return fd_capacity > SRV_RIGHTS_MAX ? SRV_RIGHTS_MAX : (int)fd_capacity;
}

int __posix_event_export_allowed(int fd);

static int message_extract_rights(const struct msghdr *message, int rights[SRV_RIGHTS_MAX], size_t *count_out) {
    *count_out = 0;
    if (message->msg_control == 0 || message->msg_controllen == 0) {
        return 0;
    }
    uintptr_t control = (uintptr_t)message->msg_control;
    if (message->msg_controllen > UINTPTR_MAX - control) {
        errno = EINVAL;
        return -1;
    }
    uintptr_t end = control + message->msg_controllen;
    /* glibc's traversal takes a mutable header; traverse a local copy without
     * casting away const or modifying the caller's message. */
    struct msghdr cursor = *message;
    for (struct cmsghdr *cmsg = CMSG_FIRSTHDR(&cursor); cmsg != 0; cmsg = CMSG_NXTHDR(&cursor, cmsg)) {
        uintptr_t position = (uintptr_t)cmsg;
        if (position < control || position > end || cmsg->cmsg_len < CMSG_LEN(0) ||
            cmsg->cmsg_len > end - position) {
            errno = EINVAL;
            return -1;
        }
        if (cmsg->cmsg_level != SOL_SOCKET || cmsg->cmsg_type != SCM_RIGHTS) {
            errno = ENOSYS;
            return -1;
        }
        size_t bytes = cmsg->cmsg_len - CMSG_LEN(0);
        if ((bytes % sizeof(int)) != 0 || bytes == 0) {
            errno = EINVAL;
            return -1;
        }
        size_t count = bytes / sizeof(int);
        if (*count_out + count > SRV_RIGHTS_MAX) {
            errno = EINVAL;
            return -1;
        }
        memcpy(&rights[*count_out], CMSG_DATA(cmsg), bytes);
        for (size_t i=0; i<count; i++)
            if (!__posix_event_export_allowed(rights[*count_out+i])) return -1;
        *count_out += count;
    }
    return 0;
}

static void message_store_rights(struct msghdr *message, const int rights[SRV_RIGHTS_MAX], size_t count) {
    size_t capacity = message->msg_controllen;
    message->msg_controllen = 0;
    if (message->msg_control == 0 || count == 0) {
        return;
    }
    size_t needed = CMSG_LEN(count * sizeof(int));
    if (needed > capacity) {
        return;
    }
    struct cmsghdr *cmsg = (struct cmsghdr *)message->msg_control;
    cmsg->cmsg_len = needed;
    cmsg->cmsg_level = SOL_SOCKET;
    cmsg->cmsg_type = SCM_RIGHTS;
    memcpy(CMSG_DATA(cmsg), rights, count * sizeof(int));
    message->msg_controllen = needed;
}

static int message_iov_length(const struct msghdr *message, size_t *length_out) {
    size_t total = 0;
    for (size_t i = 0; i < message->msg_iovlen; i++) {
        size_t length = message->msg_iov[i].iov_len;
        if (total + length < total) {
            errno = EINVAL;
            return -1;
        }
        total += length;
    }
    *length_out = total;
    return 0;
}

static int gather_message_iov(const struct msghdr *message, uint8_t **buffer_out, size_t *length_out) {
    *buffer_out = 0;
    *length_out = 0;
    if (message_iov_length(message, length_out) < 0) {
        return -1;
    }
    if (*length_out == 0) {
        return 0;
    }
    uint8_t *buffer = malloc(*length_out);
    if (buffer == 0) {
        errno = ENOMEM;
        return -1;
    }
    size_t offset = 0;
    for (size_t i = 0; i < message->msg_iovlen; i++) {
        memcpy(buffer + offset, message->msg_iov[i].iov_base, message->msg_iov[i].iov_len);
        offset += message->msg_iov[i].iov_len;
    }
    *buffer_out = buffer;
    return 0;
}

static void scatter_message_iov(const struct msghdr *message, const uint8_t *buffer, size_t length) {
    size_t offset = 0;
    for (size_t i = 0; i < message->msg_iovlen && offset < length; i++) {
        size_t remaining = length - offset;
        size_t count = message->msg_iov[i].iov_len < remaining ? message->msg_iov[i].iov_len : remaining;
        if (count != 0) {
            memcpy(message->msg_iov[i].iov_base, buffer + offset, count);
            offset += count;
        }
    }
}

/* A pipe message syscall may block.  Never retry it after a signal handler
 * closes or replaces either the public descriptor or its backing descriptor. */
static long unix_message_call(int fd, int native_fd, const struct srv_pipe_message_layout *layout,
    struct srv_pipe_message *ancillary, int receiving, const int *rights, size_t rights_count) {
    uint64_t identity = __posix_event_capture_identity(fd);
    uint64_t native_identity = fd == native_fd ? identity : __posix_event_capture_identity(native_fd);
    if (!identity || !native_identity) return SRV_ERR_BADF;
    uint64_t right_identities[SRV_RIGHTS_MAX];
    for (size_t i = 0; i < rights_count; i++) {
        right_identities[i] = __posix_event_capture_identity(rights[i]);
        if (!right_identities[i]) return SRV_ERR_BADF;
    }
    for (;;) {
        long result = receiving ? srv_pipe_recvmsg_message(native_fd, layout, ancillary) :
            srv_pipe_sendmsg_message(native_fd, layout, ancillary);
        if (result != SRV_ERR_INTR) return result;
        int restart = __posix_signal_dispatch_pending_restartable();
        if (!__posix_event_identity_current(fd, identity) ||
            (fd != native_fd && !__posix_event_identity_current(native_fd, native_identity)))
            return SRV_ERR_BADF;
        for (size_t i = 0; i < rights_count; i++) {
            if (!__posix_event_identity_current(rights[i], right_identities[i]))
                return SRV_ERR_BADF;
        }
        if (!restart) return SRV_ERR_INTR;
    }
}

static int message_error(long result) {
    errno = result == -1 ? EIO : (int)-result;
    return -1;
}

ssize_t sendto(int fd,
    const void *buffer,
    size_t length,
    int flags,
    const struct sockaddr *dest_addr,
    socklen_t addrlen) {
    (void)flags;
    struct posix_socket *socket = socket_at(fd);
    if (socket == 0 || socket->type != SOCK_DGRAM || socket->listener_fd < 0 ||
        dest_addr == 0 || addrlen < sizeof(struct sockaddr_in)) {
        errno = EINVAL;
        return -1;
    }
    if ((flags & ~(MSG_DONTWAIT | MSG_NOSIGNAL)) != 0) {
        errno = EINVAL;
        return -1;
    }
    if (socket->shutdown_write) {
        errno = EPIPE;
        return -1;
    }

    uint32_t remote_ip;
    uint16_t port;
    if(endpoint(socket,dest_addr,addrlen,&remote_ip,&port,0)<0) return -1;
    if (port == 0 || remote_ip == INADDR_ANY) {
        errno = EINVAL;
        return -1;
    }

    return udp_send_sys(socket->listener_fd, remote_ip, port, buffer, length, flags);
}

ssize_t sendmsg(int fd, const struct msghdr *message, int flags) {
    if (!message_iov_valid(message)) {
        return -1;
    }
    if ((flags & ~(MSG_DONTWAIT | MSG_NOSIGNAL)) != 0) {
        errno = EINVAL;
        return -1;
    }
    int rights[SRV_RIGHTS_MAX];
    size_t rights_count = 0;
    if (message_extract_rights(message, rights, &rights_count) < 0) {
        return -1;
    }
    for (size_t i = 0; i < rights_count; i++) {
        if (socket_at(rights[i])) { errno = EOPNOTSUPP; return -1; }
    }
    struct posix_socket *socket = socket_at(fd);
    int seqpacket = !socket && native_seqpacket(fd);
    size_t payload_length = 0;
    if (message_iov_length(message, &payload_length) < 0) return -1;
    if (rights_count && !payload_length) { errno = EINVAL; return -1; }
    if (seqpacket && message->msg_name != 0) { errno = EOPNOTSUPP; return -1; }
    if ((!socket || (socket->domain == AF_UNIX && socket->type == SOCK_STREAM)) &&
        message->msg_name == 0 && (payload_length || seqpacket)) {
        int native_fd = socket ? socket->listener_fd : fd;
        if (socket && (socket->shutdown_write || native_fd < 0)) {
            errno = socket->shutdown_write ? EPIPE : ENOTCONN;
            return -1;
        }
        struct srv_pipe_message_layout layout = {
            .iov = (const struct srv_iovec *)message->msg_iov,
            .iov_count = message->msg_iovlen,
        };
        struct srv_pipe_message ancillary = {0};
        ancillary.count = (uint32_t)rights_count;
        ancillary.flags = (flags & MSG_DONTWAIT) ? SRV_PIPE_MSG_DONTWAIT : 0;
        if (flags & MSG_NOSIGNAL) ancillary.flags |= SRV_PIPE_MSG_NOSIGNAL;
        for (size_t i = 0; i < rights_count; i++) ancillary.fds[i] = rights[i];
        long result = unix_message_call(fd, native_fd, &layout, &ancillary, 0, rights, rights_count);
        if (result != SRV_ERR_NOTSUP) {
            if (result == SRV_ERR_PIPE || result >= 0) {
                int saved_errno = errno;
                (void)__posix_signal_dispatch_pending();
                errno = saved_errno;
            }
            return result < 0 ? message_error(result) : result;
        }
    }
    if (seqpacket || rights_count) { errno = EOPNOTSUPP; return -1; }
    if (message->msg_name != 0 || (socket != 0 && socket->type == SOCK_DGRAM)) {
        uint8_t *buffer = 0;
        size_t length = 0;
        if (gather_message_iov(message, &buffer, &length) < 0) {
            return -1;
        }
        ssize_t result;
        if (message->msg_name != 0) {
            result = sendto(fd, buffer, length, flags, message->msg_name, message->msg_namelen);
        } else {
            result = send(fd, buffer, length, flags);
        }
        free(buffer);
        return result;
    }

    ssize_t total = 0;
    for (size_t i = 0; i < message->msg_iovlen; i++) {
        const uint8_t *base = (const uint8_t *)message->msg_iov[i].iov_base;
        size_t offset = 0;
        while (offset < message->msg_iov[i].iov_len) {
            ssize_t count = send(fd, base + offset, message->msg_iov[i].iov_len - offset, flags);
            if (count < 0) {
                return total > 0 ? total : -1;
            }
            if (count == 0) {
                return total;
            }
            offset += (size_t)count;
            total += count;
        }
    }
    return total;
}

ssize_t recvfrom(int fd,
    void *buffer,
    size_t length,
    int flags,
    struct sockaddr *src_addr,
    socklen_t *addrlen) {
    if ((flags & ~(MSG_DONTWAIT | MSG_NOSIGNAL | MSG_PEEK)) != 0) {
        errno = EINVAL;
        return -1;
    }
    if ((flags & MSG_PEEK) != 0) {
        errno = ENOSYS;
        return -1;
    }
    struct posix_socket *socket = socket_at(fd);
    if (socket == 0 || socket->type != SOCK_DGRAM || socket->listener_fd < 0) {
        errno = EINVAL;
        return -1;
    }
    if (socket->shutdown_read) {
        return 0;
    }

    uint32_t remote_ip = 0;
    uint16_t remote_port = 0;
    long result = udp_recvfrom_sys(fd,
        buffer,
        length,
        &remote_ip,
        &remote_port,
        (flags & MSG_DONTWAIT) != 0);
    if (result < 0) {
        return -1;
    }

    if (src_addr != 0 && addrlen != 0) {
        if(fill_endpoint(socket->domain,remote_ip,remote_port,src_addr,addrlen)<0) return -1;
    }
    return result;
}

ssize_t recvmsg(int fd, struct msghdr *message, int flags) {
    if (!message_iov_valid(message)) {
        return -1;
    }
    if ((flags & ~(MSG_DONTWAIT | MSG_NOSIGNAL | MSG_PEEK | MSG_CMSG_CLOEXEC)) != 0) {
        errno = EINVAL;
        return -1;
    }
    size_t capacity = 0;
    if (message_iov_length(message, &capacity) < 0) {
        return -1;
    }
    struct posix_socket *socket = socket_at(fd);
    int seqpacket = !socket && native_seqpacket(fd);
    if (seqpacket && message->msg_name != 0) { errno = EOPNOTSUPP; return -1; }
    if (!socket || (socket->domain == AF_UNIX && socket->type == SOCK_STREAM)) {
        int native_fd = socket ? socket->listener_fd : fd;
        if (native_fd < 0) { errno = ENOTCONN; return -1; }
        /* The received bytes may overlap message itself.  Keep the original
         * control destination and capacity before the kernel scatters data. */
        struct msghdr output = *message;
        struct srv_pipe_message_layout layout = {
            .iov = (const struct srv_iovec *)message->msg_iov,
            .iov_count = message->msg_iovlen,
            .control = message->msg_control,
            .control_length = message->msg_controllen,
            .header = message,
            .header_length = sizeof(*message),
        };
        struct srv_pipe_message ancillary = {0};
        if (socket && socket->shutdown_read) layout.iov_count = 0;
        ancillary.count = (uint32_t)message_rights_capacity(message);
        if (flags & MSG_DONTWAIT) ancillary.flags |= SRV_PIPE_MSG_DONTWAIT;
        if (flags & MSG_CMSG_CLOEXEC) ancillary.flags |= SRV_PIPE_MSG_CLOEXEC;
        if (flags & MSG_PEEK) ancillary.flags |= SRV_PIPE_MSG_PEEK;
        long result = unix_message_call(fd, native_fd, &layout, &ancillary, 1, 0, 0);
        if (result != SRV_ERR_NOTSUP) {
            if (result < 0) return message_error(result);
            int rights[SRV_RIGHTS_MAX];
            for (size_t i = 0; i < ancillary.count; i++) rights[i] = ancillary.fds[i];
            message_store_rights(&output, rights, ancillary.count);
            message->msg_controllen = output.msg_controllen;
            message->msg_flags = ((ancillary.flags & SRV_PIPE_MSG_CTRUNC) ? MSG_CTRUNC : 0) |
                                 ((ancillary.flags & SRV_PIPE_MSG_TRUNC) ? MSG_TRUNC : 0);
            int saved_errno = errno;
            (void)__posix_signal_dispatch_pending();
            errno = saved_errno;
            return result;
        }
    }
    if (seqpacket) { errno = EOPNOTSUPP; return -1; }
    message->msg_flags = 0;
    message->msg_controllen = 0;
    if (socket != 0 && socket->type == SOCK_DGRAM) {
        /* The kernel receive API consumes one datagram and returns copied
         * bytes. Read its bounded maximum to retain truncation information,
         * including a zero-capacity receive that still consumes a datagram. */
        uint8_t *buffer = malloc(SRV_NET_UDP_PAYLOAD_MAX);
        if (buffer == 0) {
            errno = ENOMEM;
            return -1;
        }
        socklen_t addrlen = message->msg_namelen;
        ssize_t count = recvfrom(fd, buffer, SRV_NET_UDP_PAYLOAD_MAX,
            flags & ~MSG_CMSG_CLOEXEC, (struct sockaddr *)message->msg_name,
            message->msg_name != 0 ? &addrlen : 0);
        if (count >= 0) {
            if (message->msg_name != 0) {
                message->msg_namelen = addrlen;
            }
            size_t copied = (size_t)count < capacity ? (size_t)count : capacity;
            scatter_message_iov(message, buffer, copied);
            if ((size_t)count > capacity) {
                message->msg_flags |= MSG_TRUNC;
            }
            count = (ssize_t)copied;
        }
        free(buffer);
        return count;
    }
    if (capacity == 0) {
        return 0;
    }

    if (message->msg_name != 0 || (flags & MSG_PEEK) != 0) {
        uint8_t *buffer = malloc(capacity);
        if (buffer == 0) {
            errno = ENOMEM;
            return -1;
        }
        socklen_t addrlen = message->msg_namelen;
        ssize_t count = recv(fd, buffer, capacity, flags & ~MSG_CMSG_CLOEXEC);
        if (count >= 0) {
            if (message->msg_name != 0) {
                message->msg_namelen = addrlen;
            }
            scatter_message_iov(message, buffer, (size_t)count);
        }
        free(buffer);
        return count;
    }

    ssize_t total = 0;
    for (size_t i = 0; i < message->msg_iovlen; i++) {
        if (message->msg_iov[i].iov_len == 0) {
            continue;
        }
        ssize_t count = recv(fd, message->msg_iov[i].iov_base, message->msg_iov[i].iov_len, flags & ~MSG_CMSG_CLOEXEC);
        if (count < 0) {
            return total > 0 ? total : -1;
        }
        total += count;
        if (count == 0 || (size_t)count < message->msg_iov[i].iov_len) {
            break;
        }
    }
    return total;
}

/* IPv4 emits best-effort traffic with TOS zero. Allow clients to query
 * and explicitly select that default. Do not claim to set DSCP or ECN. */
static int ipv4_tos_default(int fd, struct posix_socket *socket) {
    if (socket ? socket->domain != AF_INET : !real_net_fd(fd)) {
        errno = socket ? ENOPROTOOPT : EBADF;
        return -1;
    }
    return 0;
}

static int multicast_index4(uint32_t address) {
    if(!address) return 0;
    struct srv_net_status_info info;
    if(!srv_net_status_info(&info) && ntohl(address)==info.local_ip) return 1;
    struct srv_alt_ipv4 alt;
    return secondary_ipv4(&alt) && alt.address==address?3:-1;
}
static int multicast_option(struct posix_socket *s,int level,int opt,const void *value,socklen_t len) {
    bool v6=level==IPPROTO_IPV6;
    if(!s) { errno=EBADF;return -1; }
    if(!value || s->type!=SOCK_DGRAM || s->domain!=(v6?AF_INET6:AF_INET)) {
        errno=EINVAL;return -1;
    }
    unsigned op;
    int index4=0;
    uint32_t arg=0,source=0;
    if(opt==(v6?MCAST_JOIN_SOURCE_GROUP:IP_ADD_SOURCE_MEMBERSHIP) ||
       opt==(v6?MCAST_LEAVE_SOURCE_GROUP:IP_DROP_SOURCE_MEMBERSHIP)) {
        op=opt==(v6?MCAST_JOIN_SOURCE_GROUP:IP_ADD_SOURCE_MEMBERSHIP)?
            SRV_GROUP_ADD_SOURCE:SRV_GROUP_DROP_SOURCE;
        if(v6) {
            struct group_source_req req;
            struct sockaddr_in6 group,from;
            if(len<sizeof(req)) goto invalid;
            memcpy(&req,value,sizeof(req));
            memcpy(&group,&req.gsr_group,sizeof(group));
            memcpy(&from,&req.gsr_source,sizeof(from));
            unsigned index=req.gsr_interface?req.gsr_interface:
                group.sin6_scope_id?group.sin6_scope_id:from.sin6_scope_id?from.sin6_scope_id:s->multicast_if;
            if(group.sin6_family!=AF_INET6 || from.sin6_family!=AF_INET6 ||
               (group.sin6_scope_id && group.sin6_scope_id!=index) ||
               (from.sin6_scope_id && from.sin6_scope_id!=index) ||
               !IN6_IS_ADDR_MULTICAST(&group.sin6_addr) || IN6_IS_ADDR_MULTICAST(&from.sin6_addr) ||
               IN6_IS_ADDR_UNSPECIFIED(&from.sin6_addr)) goto invalid;
            long g=srv_syscall3(SYS_NET_IPV6,SRV_IP6_INTERN,index?index:1,(long)&group.sin6_addr);
            long a=srv_syscall3(SYS_NET_IPV6,SRV_IP6_INTERN,index?index:1,(long)&from.sin6_addr);
            if(g<0 || a<0) goto invalid;
            arg=g;source=a;
        } else {
            struct ip_mreq_source req;
            if(len<sizeof(req)) goto invalid;
            memcpy(&req,value,sizeof(req));
            index4=multicast_index4(req.imr_interface.s_addr);
            arg=ntohl(req.imr_multiaddr.s_addr);
            source=ntohl(req.imr_sourceaddr.s_addr);
            if(!IN_MULTICAST(arg) || !source || source>=0xe0000000u || SRV_IP6_KEY(source)) goto invalid;
        }
    } else if(opt==(v6?IPV6_JOIN_GROUP:IP_ADD_MEMBERSHIP) || opt==(v6?IPV6_LEAVE_GROUP:IP_DROP_MEMBERSHIP)) {
        op=opt==(v6?IPV6_JOIN_GROUP:IP_ADD_MEMBERSHIP)?SRV_GROUP_JOIN:SRV_GROUP_LEAVE;
        if(v6) {
            struct ipv6_mreq req;
            if(len<sizeof(req)) goto invalid;
            memcpy(&req,value,sizeof(req));
            if(!IN6_IS_ADDR_MULTICAST(&req.ipv6mr_multiaddr)) goto invalid;
            long id=srv_syscall3(SYS_NET_IPV6,SRV_IP6_INTERN,
                                 req.ipv6mr_interface?req.ipv6mr_interface:s->multicast_if,(long)&req.ipv6mr_multiaddr);
            if(id<0) goto invalid;
            arg=id;
        } else {
            struct ip_mreq req;
            if(len<sizeof(req)) goto invalid;
            memcpy(&req,value,sizeof(req));
            index4=multicast_index4(req.imr_interface.s_addr);
            arg=ntohl(req.imr_multiaddr.s_addr);
            if(!IN_MULTICAST(arg)) goto invalid;
        }
    } else {
        if(len>=sizeof(arg)) memcpy(&arg,value,sizeof(arg));
        else if(!v6 && len==1) arg=*(const unsigned char *)value;
        else goto invalid;
        if(opt==(v6?IPV6_MULTICAST_IF:IP_MULTICAST_IF)) {
            if(v6) {
                if(arg && arg!=1 && (arg!=3 || !secondary_interface())) goto invalid;
                s->multicast_if=arg;
                return 0;
            }
            int index=multicast_index4(arg);
            if(index<0 || srv_syscall3(SYS_NET_IPV6,SRV_GROUP_IP4_IF,s->listener_fd,index)<0) goto invalid;
            s->multicast_if=arg;
            return 0;
        }
        if(opt==(v6?IPV6_MULTICAST_LOOP:IP_MULTICAST_LOOP)) { op=SRV_GROUP_LOOP;arg=!!arg; }
        else op=SRV_GROUP_HOPS;
    }
    if(index4<0) goto invalid;
    if(index4==3) arg|=SRV_GROUP_ALT4;
    long result=source?srv_syscall5(SYS_NET_IPV6,op,s->listener_fd,arg,source,0):
                       srv_syscall3(SYS_NET_IPV6,op,s->listener_fd,arg);
    if(result==0) return 0;
    if(result==SRV_ERR_ADDRINUSE) { errno=EADDRINUSE;return -1; }
invalid:
    errno=EINVAL;return -1;
}

int setsockopt(int fd, int level, int option_name, const void *option_value, socklen_t option_len) {
    struct posix_socket *socket = socket_at(fd);
    if((level==IPPROTO_IP && (option_name==IP_ADD_SOURCE_MEMBERSHIP || option_name==IP_DROP_SOURCE_MEMBERSHIP ||
        option_name==IP_MULTICAST_IF || option_name==IP_ADD_MEMBERSHIP ||
        option_name==IP_DROP_MEMBERSHIP || option_name==IP_MULTICAST_LOOP || option_name==IP_MULTICAST_TTL)) ||
       (level==IPPROTO_IPV6 && (option_name==MCAST_JOIN_SOURCE_GROUP || option_name==MCAST_LEAVE_SOURCE_GROUP ||
        option_name==IPV6_MULTICAST_IF || option_name==IPV6_JOIN_GROUP ||
        option_name==IPV6_LEAVE_GROUP || option_name==IPV6_MULTICAST_LOOP || option_name==IPV6_MULTICAST_HOPS)))
        return multicast_option(socket,level,option_name,option_value,option_len);
    if(level==IPPROTO_IPV6 && option_name==IPV6_V6ONLY && socket && socket->domain==AF_INET6) {
        if(!option_value || option_len<sizeof(int) || socket->listening) { errno=EINVAL;return -1; }
        int value;memcpy(&value,option_value,sizeof(value));socket->v6only=!!value;
        return 0;
    }
    if (level == SOL_SOCKET && option_name == SO_BROADCAST) {
        if (!option_value || option_len < sizeof(int)) { errno = EINVAL; return -1; }
        int value;
        memcpy(&value, option_value, sizeof(value));
        return udp_broadcast_option(fd, socket, 1, &value);
    }
    if (level == IPPROTO_IP && option_name == IP_TOS) {
        if (!option_value || option_len < sizeof(int)) { errno = EINVAL; return -1; }
        if (ipv4_tos_default(fd, socket) < 0) return -1;
        int value;
        memcpy(&value, option_value, sizeof(value));
        if (value != 0) { errno = ENOPROTOOPT; return -1; }
        return 0;
    }
    if (level == IPPROTO_IP && option_name == IP_TTL) {
        if (!option_value || option_len < sizeof(int)) { errno = EINVAL; return -1; }
        int value;
        memcpy(&value, option_value, sizeof(value));
        return ipv4_ttl_option(fd, socket, 1, &value);
    }
    int is_real_net = socket == 0 && real_net_fd(fd);
    struct real_socket_options *real = is_real_net ? real_options_for_fd(fd, 1) : 0;
    if ((socket == 0 && !is_real_net) || option_value == 0) {
        errno = EINVAL;
        return -1;
    }
    if (is_real_net && real == 0) {
        errno = EMFILE;
        return -1;
    }
    if (level != SOL_SOCKET && level != IPPROTO_TCP) {
        errno = ENOSYS;
        return -1;
    }
    if (level == IPPROTO_TCP) {
        if (option_name != TCP_NODELAY || option_len < sizeof(int)) {
            errno = option_name == TCP_NODELAY ? EINVAL : ENOSYS;
            return -1;
        }
        if (socket != 0 && socket->type != SOCK_STREAM) {
            errno = ENOPROTOOPT;
            return -1;
        }
        if (socket != 0) {
            socket->tcp_nodelay = (*(const int *)option_value) != 0;
        } else {
            real->tcp_nodelay = (*(const int *)option_value) != 0;
        }
        return 0;
    }
    switch (option_name) {
    case SO_REUSEADDR:
    case SO_KEEPALIVE:
    case SO_RCVBUF:
    case SO_SNDBUF:
        if (option_len < sizeof(int)) {
            errno = EINVAL;
            return -1;
        }
        break;
    case SO_LINGER:
        if (option_len < sizeof(struct linger)) {
            errno = EINVAL;
            return -1;
        }
        break;
    default:
        break;
    }

    int value = *(const int *)option_value;
    switch (option_name) {
    case SO_REUSEADDR:
        if (socket != 0) {
            socket->so_reuseaddr = value != 0;
        } else {
            real->so_reuseaddr = value != 0;
        }
        return 0;
    case SO_KEEPALIVE:
        if (socket != 0) {
            socket->so_keepalive = value != 0;
        } else {
            real->so_keepalive = value != 0;
        }
        return 0;
    case SO_RCVBUF:
        if (socket != 0) {
            socket->so_rcvbuf = value > 0 ? value : socket->so_rcvbuf;
        } else {
            real->so_rcvbuf = value > 0 ? value : real->so_rcvbuf;
        }
        return 0;
    case SO_SNDBUF:
        if (socket != 0) {
            socket->so_sndbuf = value > 0 ? value : socket->so_sndbuf;
        } else {
            real->so_sndbuf = value > 0 ? value : real->so_sndbuf;
        }
        return 0;
    case SO_LINGER:
        if (socket != 0) {
            socket->so_linger = *(const struct linger *)option_value;
        } else {
            real->so_linger = *(const struct linger *)option_value;
        }
        return 0;
    default:
        errno = ENOSYS;
        return -1;
    }
}

int getsockopt(int fd, int level, int option_name, void *option_value, socklen_t *option_len) {
    struct posix_socket *socket = socket_at(fd);
    if(level==IPPROTO_IPV6 && option_name==IPV6_V6ONLY && socket && socket->domain==AF_INET6) {
        if(!option_value || !option_len || *option_len<sizeof(int)) { errno=EINVAL;return -1; }
        memcpy(option_value,&socket->v6only,sizeof(int));*option_len=sizeof(int);
        return 0;
    }
    if(socket && socket->type==SOCK_DGRAM &&
       ((level==IPPROTO_IPV6 && option_name==IPV6_MULTICAST_IF && socket->domain==AF_INET6) ||
        (level==IPPROTO_IP && option_name==IP_MULTICAST_IF && socket->domain==AF_INET))) {
        if(!option_value || !option_len || *option_len<sizeof(unsigned)) { errno=EINVAL;return -1; }
        memcpy(option_value,&socket->multicast_if,sizeof(unsigned));
        *option_len=sizeof(unsigned);
        return 0;
    }
    if (level == SOL_SOCKET && option_name == SO_BROADCAST) {
        if (!option_value || !option_len || *option_len < sizeof(int)) { errno = EINVAL; return -1; }
        int value;
        if (udp_broadcast_option(fd, socket, 0, &value) < 0) return -1;
        memcpy(option_value, &value, sizeof(value));
        *option_len = sizeof(value);
        return 0;
    }
    if (level == IPPROTO_IP && option_name == IP_TOS) {
        if (!option_value || !option_len || *option_len < sizeof(int)) { errno = EINVAL; return -1; }
        if (ipv4_tos_default(fd, socket) < 0) return -1;
        int value = 0;
        memcpy(option_value, &value, sizeof(value));
        *option_len = sizeof(value);
        return 0;
    }
    if (level == IPPROTO_IP && option_name == IP_TTL) {
        if (!option_value || !option_len || *option_len < sizeof(int)) { errno = EINVAL; return -1; }
        int value;
        if (ipv4_ttl_option(fd, socket, 0, &value) < 0) return -1;
        memcpy(option_value, &value, sizeof(value));
        *option_len = sizeof(value);
        return 0;
    }
    if (!socket && level == SOL_SOCKET && (option_name == SO_TYPE || option_name == SO_ERROR) &&
        native_seqpacket(fd)) {
        if (!option_value || !option_len || *option_len < sizeof(int)) { errno = EINVAL; return -1; }
        *(int *)option_value = option_name == SO_TYPE ? SOCK_SEQPACKET : 0;
        *option_len = sizeof(int);
        return 0;
    }
    int is_real_net = socket == 0 && real_net_fd(fd);
    struct real_socket_options *real = is_real_net ? real_options_for_fd(fd, 1) : 0;
    if ((socket == 0 && !is_real_net) ||
        option_value == 0 ||
        option_len == 0 ||
        *option_len < sizeof(int)) {
        errno = EINVAL;
        return -1;
    }
    if (is_real_net && real == 0) {
        errno = EMFILE;
        return -1;
    }
    if (level != SOL_SOCKET && level != IPPROTO_TCP) {
        errno = ENOSYS;
        return -1;
    }
    if (level == IPPROTO_TCP) {
        if (option_name != TCP_NODELAY) {
            errno = ENOSYS;
            return -1;
        }
        if (socket != 0 && socket->type != SOCK_STREAM) {
            errno = ENOPROTOOPT;
            return -1;
        }
        *(int *)option_value = socket != 0 ? socket->tcp_nodelay : real->tcp_nodelay;
        *option_len = sizeof(int);
        return 0;
    }
    switch (option_name) {
    case SO_LINGER:
        if (*option_len < sizeof(struct linger)) {
            errno = EINVAL;
            return -1;
        }
        *(struct linger *)option_value = socket != 0 ? socket->so_linger : real->so_linger;
        *option_len = sizeof(struct linger);
        return 0;
    default:
        break;
    }
    if (*option_len < sizeof(int)) {
        errno = EINVAL;
        return -1;
    }
    switch (option_name) {
    case SO_ERROR:
        if (socket != 0 && socket->type == SOCK_STREAM && socket->listener_fd >= 0 && !socket->listening) {
            int error = socket_error_for_fd(socket->listener_fd);
            if (socket_trace_enabled()) {
                fprintf(stderr,
                    "srvros-socket: getsockopt SO_ERROR pseudo=%d real=%d error=%d connecting=%d connected=%d\n",
                    fd,
                    socket->listener_fd,
                    error,
                    socket->connecting,
                    socket->connected);
            }
            *(int *)option_value = error;
            if (error == 0 && socket->connecting) {
                socket->connecting = 0;
                socket->connected = 1;
            } else if (error != 0 && error != EINPROGRESS) {
                socket->connecting = 0;
                socket->connected = 0;
            }
        } else if (socket == 0) {
            int error = socket_error_for_fd(fd);
            if (error == ENOTCONN) {
                errno = EBADF;
                return -1;
            }
            *(int *)option_value = error;
        } else {
            *(int *)option_value = 0;
        }
        break;
    case SO_TYPE:
        *(int *)option_value = socket != 0 ? socket->type : real->type;
        break;
    case SO_ACCEPTCONN:
        *(int *)option_value = socket != 0 && socket->type == SOCK_STREAM && socket->listening;
        break;
    case SO_REUSEADDR:
        *(int *)option_value = socket != 0 ? socket->so_reuseaddr : real->so_reuseaddr;
        break;
    case SO_KEEPALIVE:
        *(int *)option_value = socket != 0 ? socket->so_keepalive : real->so_keepalive;
        break;
    case SO_RCVBUF:
        *(int *)option_value = socket != 0 ? socket->so_rcvbuf : real->so_rcvbuf;
        break;
    case SO_SNDBUF:
        *(int *)option_value = socket != 0 ? socket->so_sndbuf : real->so_sndbuf;
        break;
    default:
        errno = ENOSYS;
        return -1;
    }
    *option_len = sizeof(int);
    return 0;
}

uint16_t htons(uint16_t value) {
    return (uint16_t)((value << 8) | (value >> 8));
}

uint16_t ntohs(uint16_t value) {
    return htons(value);
}

uint32_t htonl(uint32_t value) {
    return ((value & 0x000000ffu) << 24) |
        ((value & 0x0000ff00u) << 8) |
        ((value & 0x00ff0000u) >> 8) |
        ((value & 0xff000000u) >> 24);
}

uint32_t ntohl(uint32_t value) {
    return htonl(value);
}

static int parse_legacy_ipv4_part(const char **text, uint32_t *part) {
    const char *p = *text;
    uint32_t base = 10;
    if (*p == '0') {
        base = 8;
        if (p[1] == 'x' || p[1] == 'X') {
            base = 16;
            p += 2;
        }
    }

    const char *digits = p;
    uint32_t value = 0;
    for (;; ++p) {
        uint32_t digit;
        if (*p >= '0' && *p <= '9') {
            digit = (uint32_t)(*p - '0');
        } else if (*p >= 'a' && *p <= 'f') {
            digit = (uint32_t)(*p - 'a' + 10);
        } else if (*p >= 'A' && *p <= 'F') {
            digit = (uint32_t)(*p - 'A' + 10);
        } else {
            break;
        }
        if (digit >= base || value > (UINT32_MAX - digit) / base) {
            return 0;
        }
        value = value * base + digit;
    }
    if (p == digits) {
        return 0;
    }
    *text = p;
    *part = value;
    return 1;
}

int inet_aton(const char *src, struct in_addr *dst) {
    if (src == 0) {
        return 0;
    }

    const char *p = src;
    uint32_t prefix = 0;
    unsigned prefix_parts = 0;
    uint32_t last;
    for (;;) {
        if (!parse_legacy_ipv4_part(&p, &last)) {
            return 0;
        }
        if (*p != '.') {
            break;
        }
        if (prefix_parts == 3 || last > 255) {
            return 0;
        }
        prefix = (prefix << 8) | last;
        ++prefix_parts;
        ++p;
    }

    while (*p == ' ' || (*p >= '\t' && *p <= '\r')) {
        ++p;
    }
    if (*p != '\0') {
        return 0;
    }

    if (prefix_parts != 0) {
        unsigned last_bits = (4 - prefix_parts) * 8;
        if (last >= (UINT32_C(1) << last_bits)) {
            return 0;
        }
        last |= prefix << last_bits;
    }
    if (dst != 0) {
        dst->s_addr = srv_ip_to_sockaddr(last);
    }
    return 1;
}

static int parse_decimal_octet(const char **text, uint32_t *octet) {
    uint32_t value = 0;
    int digits = 0;
    while (**text >= '0' && **text <= '9') {
        value = value * 10 + (uint32_t)(**text - '0');
        if (value > 255) {
            return 0;
        }
        (*text)++;
        digits++;
    }
    *octet = value;
    return digits > 0;
}

int inet_pton(int af, const char *src, void *dst) {
    if(af==AF_INET6 && src && dst) return parse_ipv6(src,dst);
    if (af != AF_INET || src == 0 || dst == 0) {
        errno = EAFNOSUPPORT;
        return -1;
    }
    uint32_t parts[4];
    const char *p = src;
    for (int i = 0; i < 4; i++) {
        if (!parse_decimal_octet(&p, &parts[i])) {
            return 0;
        }
        if (i < 3) {
            if (*p != '.') {
                return 0;
            }
            p++;
        }
    }
    if (*p != '\0') {
        return 0;
    }
    uint32_t ip = (parts[0] << 24) | (parts[1] << 16) | (parts[2] << 8) | parts[3];
    ((struct in_addr *)dst)->s_addr = srv_ip_to_sockaddr(ip);
    return 1;
}

static char *write_u8(char *out, uint8_t value) {
    char digits[3];
    int count = 0;
    if (value == 0) {
        *out++ = '0';
        return out;
    }
    while (value > 0) {
        digits[count++] = (char)('0' + (value % 10));
        value /= 10;
    }
    while (count > 0) {
        *out++ = digits[--count];
    }
    return out;
}

const char *inet_ntop(int af, const void *src, char *dst, socklen_t size) {
    if(af==AF_INET6 && src && dst) return format_ipv6(src,dst,size);
    if (af != AF_INET || src == 0 || dst == 0 || size < INET_ADDRSTRLEN) {
        errno = EINVAL;
        return 0;
    }
    uint32_t ip = sockaddr_ip_to_srv(((const struct in_addr *)src)->s_addr);
    char *out = dst;
    out = write_u8(out, (uint8_t)(ip >> 24));
    *out++ = '.';
    out = write_u8(out, (uint8_t)(ip >> 16));
    *out++ = '.';
    out = write_u8(out, (uint8_t)(ip >> 8));
    *out++ = '.';
    out = write_u8(out, (uint8_t)ip);
    *out = '\0';
    return dst;
}

static int parse_service(const char *service, uint16_t *port) {
    long value = 0;
    if (service == 0 || service[0] == '\0') {
        *port = 0;
        return 1;
    }
    for (const char *p = service; *p != '\0'; p++) {
        if (*p < '0' || *p > '9') {
            return 0;
        }
        value = value * 10 + (*p - '0');
        if (value > 65535) {
            return 0;
        }
    }
    *port = (uint16_t)value;
    return 1;
}

#include <time.h>

static void dns_write_be16(unsigned char *data, uint16_t value) {
    data[0] = (unsigned char)(value >> 8);
    data[1] = (unsigned char)value;
}

static int dns_encode_name(unsigned char *packet, size_t *offset, size_t capacity, const char *name) {
    size_t label = 0;
    for (size_t i = 0;; i++) {
        if (name[i] == '.' || name[i] == '\0') {
            size_t length = i - label;
            if (length == 0 || length > 63 || *offset + length + 1 >= capacity) {
                return -1;
            }
            packet[(*offset)++] = (unsigned char)length;
            for (size_t j = label; j < i; j++) {
                packet[(*offset)++] = (unsigned char)name[j];
            }
            if (name[i] == '\0') {
                packet[(*offset)++] = 0;
                return 0;
            }
            label = i + 1;
        }
        if (i > 180) {
            return -1;
        }
    }
}

static int dns_parse_response(const unsigned char *packet, size_t length,
    uint16_t query_id, const char *question, uint32_t *ip_out) {
    uint32_t answer;
    if (srv_dns_parse_a(packet, length, query_id, question, &answer) != 1) return -1;
    *ip_out = srv_ip_to_sockaddr(answer);
    return 0;
}

static int parse_nameserver_line(const char *text, uint32_t *ip_out) {
    const char prefix[] = "nameserver";
    size_t i = 0;
    while (text[i] == ' ' || text[i] == '\t') {
        i++;
    }
    for (size_t j = 0; prefix[j] != '\0'; j++) {
        if (text[i + j] != prefix[j]) {
            return -1;
        }
    }
    i += sizeof(prefix) - 1;
    if (text[i] != ' ' && text[i] != '\t') {
        return -1;
    }
    while (text[i] == ' ' || text[i] == '\t') {
        i++;
    }

    char address[32];
    size_t used = 0;
    while (text[i] != '\0' && text[i] != '\n' && text[i] != '\r' &&
        text[i] != ' ' && text[i] != '\t' && used + 1 < sizeof(address)) {
        address[used++] = text[i++];
    }
    address[used] = '\0';
    struct in_addr parsed;
    if (used == 0 || inet_pton(AF_INET, address, &parsed) != 1) {
        return -1;
    }
    *ip_out = parsed.s_addr;
    return 0;
}

static int read_resolv_conf(uint32_t *ip_out) {
    char buffer[256];
    int fd = open("/fat/etc/resolv.conf", O_RDONLY);
    if (fd < 0) {
        return -1;
    }
    ssize_t count = read(fd, buffer, sizeof(buffer) - 1);
    close(fd);
    if (count <= 0) {
        return -1;
    }
    buffer[count] = '\0';

    const char *line = buffer;
    while (*line != '\0') {
        if (parse_nameserver_line(line, ip_out) == 0) {
            return 0;
        }
        while (*line != '\0' && *line != '\n') {
            line++;
        }
        if (*line == '\n') {
            line++;
        }
    }
    return -1;
}

static uint32_t resolver_server_ip(void) {
    struct srv_net_status_info status;
    if (srv_net_status_info(&status) == 0 && status.dns_ip != 0) {
        return srv_ip_to_sockaddr(status.dns_ip);
    }

    const char *server = getenv("DNS_SERVER");
    struct in_addr parsed;
    if (server != 0 && server[0] != '\0' && inet_pton(AF_INET, server, &parsed) == 1) {
        return parsed.s_addr;
    }

    uint32_t ip = 0;
    if (read_resolv_conf(&ip) == 0) {
        return ip;
    }

    return srv_ip_to_sockaddr(((uint32_t)10 << 24) | ((uint32_t)0 << 16) | ((uint32_t)2 << 8) | 3);
}

static int dns_exchange(const unsigned char *query, size_t query_size,
    unsigned char *response, size_t response_size,
    bool (*accept)(const unsigned char *, size_t, void *), void *context,
    struct srv_resolver_trace *trace) {
    if (trace) trace->query_bytes = (unsigned)query_size;
    struct sockaddr_in6 server6={.sin6_family=AF_INET6,.sin6_port=htons(53)};
    /* Pin both address families to the requested link. Never fall back to
     * another network when an explicit resolver interface is unavailable. */
    const char *name=getenv("DNS_INTERFACE");
    bool second=name && !strcmp(name,"eth1");
    if(name && *name && !second && strcmp(name,"eth0")) { errno=ENODEV;return -1; }
    struct srv_alt_ipv4 alt={0};
    bool v6=!srv_syscall3(SYS_NET_IPV6,SRV_IP6_ADDRESS,
                          second?SRV_IP6_ALT_RESOLVER:SRV_IP6_RESOLVER,(long)&server6.sin6_addr);
    if(v6) server6.sin6_scope_id=second?3:1;
    if(second && !v6 && (!secondary_ipv4(&alt) || !alt.dns)) { errno=ENODEV;return -1; }
    int fd = socket(v6?AF_INET6:AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (fd < 0) {
        if (trace) trace->socket_error = errno;
        return -1;
    }

    struct sockaddr_in address;
    memset(&address, 0, sizeof(address));
    address.sin_family = AF_INET;
    address.sin_port = htons(53);
    address.sin_addr.s_addr = v6?0:second?alt.dns:resolver_server_ip();
    if (trace) {
        trace->socket_opened = true;
        trace->server_address = address.sin_addr.s_addr;
    }

    struct pollfd pfd = {
        .fd = fd,
        .events = POLLIN,
    };
    int received = -1;
    int saved_errno;
    for (unsigned attempt = 0; attempt < SRV_RESOLVER_SEND_LIMIT; attempt++) {
        ssize_t sent = sendto(fd, query, query_size, 0,
            v6?(const struct sockaddr *)&server6:(const struct sockaddr *)&address,
            v6?sizeof(server6):sizeof(address));
        if (trace) {
            trace->send_count++;
            trace->sends[attempt].result = sent;
            trace->sends[attempt].error = sent < 0 ? errno : 0;
        }
        if (sent < 0) goto done;
        if ((size_t)sent != query_size) {
            errno = EIO;
            goto done;
        }
        struct timespec start;
        if (clock_gettime(CLOCK_MONOTONIC, &start) < 0) goto done;
        for (;;) {
            struct timespec now;
            if (clock_gettime(CLOCK_MONOTONIC, &now) < 0) goto done;
            int64_t seconds = now.tv_sec - start.tv_sec;
            long nanos = now.tv_nsec - start.tv_nsec;
            if (nanos < 0) { seconds--; nanos += 1000000000; }
            if (seconds >= 2) break;
            int elapsed = seconds < 0 ? 0 : (int)(seconds * 1000 + nanos / 1000000);
            pfd.revents = 0;
            int ready = poll(&pfd, 1, 2000 - elapsed);
            if (ready == 0) break;
            if (ready < 0) goto done;
            if (pfd.revents & POLLNVAL) {
                errno = EBADF;
                goto done;
            }
            if (!(pfd.revents & POLLIN) && (pfd.revents & (POLLERR | POLLHUP))) {
                errno = EIO;
                goto done;
            }
            if (!(pfd.revents & POLLIN)) continue;
            union { struct sockaddr_in v4;struct sockaddr_in6 v6; } source;
            memset(&source, 0, sizeof(source));
            struct iovec iov = {response, response_size};
            struct msghdr message = {.msg_name = &source, .msg_namelen = sizeof(source),
                .msg_iov = &iov, .msg_iovlen = 1};
            ssize_t count = recvmsg(fd, &message, MSG_DONTWAIT);
            if (count < 0) {
                if (errno == EAGAIN || errno == EWOULDBLOCK) continue;
                goto done;
            }
            if (trace) trace->replies++;
            bool matched=v6 ?
                message.msg_namelen==sizeof(server6) && source.v6.sin6_family==AF_INET6 &&
                source.v6.sin6_port==server6.sin6_port &&
                (!IN6_IS_ADDR_LINKLOCAL(&server6.sin6_addr) || source.v6.sin6_scope_id==server6.sin6_scope_id) && !memcmp(&source.v6.sin6_addr,&server6.sin6_addr,16) :
                message.msg_namelen==sizeof(address) && source.v4.sin_family==AF_INET &&
                source.v4.sin_port==address.sin_port && source.v4.sin_addr.s_addr==address.sin_addr.s_addr;
            if (matched &&
                !(message.msg_flags & MSG_TRUNC) &&
                accept(response, (size_t)count, context)) {
                received = (int)count;
                if (trace) trace->reply_accepted = true;
                goto done;
            }
        }
    }
    errno = ETIMEDOUT;
done:
    saved_errno = errno;
    if (trace && received < 0) trace->exchange_error = saved_errno;
    close(fd);
    errno = saved_errno;
    return received;
}

struct dns_a_question {
    struct in6_addr *v6;
    uint16_t id;
    const char *name;
    uint32_t *ip_out;
};

static bool dns_accept_a(const unsigned char *packet, size_t size, void *context) {
    struct dns_a_question *question = context;
    if(question->v6)
        return srv_dns_parse_address(packet,size,question->id,question->name,28,question->v6->s6_addr)==1;
    return dns_parse_response(packet, size, question->id, question->name, question->ip_out) == 0;
}

static int resolve_dns_udp(const char *name, uint32_t *ip_out, struct in6_addr *v6, struct srv_resolver_trace *trace) {
    unsigned char query[512] = {0};
    struct dns_a_question question = {.v6=v6, .id = 0x7372, .name = name, .ip_out = ip_out};
    dns_write_be16(query, question.id);
    dns_write_be16(query + 2, 0x0100);
    dns_write_be16(query + 4, 1);

    size_t offset = 12;
    if (dns_encode_name(query, &offset, sizeof(query), name) < 0 || offset + 4 > sizeof(query)) {
        return -1;
    }
    dns_write_be16(query + offset, v6?28:1);
    dns_write_be16(query + offset + 2, 1);

    unsigned char response[512];
    return dns_exchange(query, offset + 4, response, sizeof(response), dns_accept_a, &question, trace) < 0 ? -1 : 0;
}

static _Thread_local int resolver_error;

int *__srvros_h_errno_location(void) {
    return &resolver_error;
}

struct dns_raw_question {
    const unsigned char *wire_name;
    size_t name_size;
    uint16_t id;
    uint16_t type;
    uint16_t klass;
};

/* Decode names in the common IN records so later records can point back into
 * their RDATA. Leave other types opaque; the caller owns type-specific parsing. */
static bool dns_rdata_names(struct srv_dns_reader *reader, uint16_t type, size_t data, size_t end) {
    unsigned names = 1;
    size_t prefix = 0;
    size_t suffix = 0;
    switch (type) {
    case 2:  /* NS */
    case 5:  /* CNAME */
    case 12: /* PTR */
    case 39: /* DNAME */
        break;
    case 6:  /* SOA */
        names = 2;
        suffix = 20;
        break;
    case 15: /* MX */
        prefix = 2;
        break;
    case 33: /* SRV */
        prefix = 6;
        break;
    default:
        return true;
    }
    if (end - data < prefix + suffix) return false;
    data += prefix;
    end -= suffix;
    unsigned char name[SRV_DNS_NAME_MAX];
    size_t name_size;
    size_t saved_length = reader->length;
    reader->length = end;
    bool valid = true;
    for (unsigned i = 0; i < names; i++) {
        if (!srv_dns_name(reader, &data, name, &name_size)) {
            valid = false;
            break;
        }
    }
    reader->length = saved_length;
    return valid && data == end;
}

static bool dns_accept_raw(const unsigned char *packet, size_t size, void *context) {
    const struct dns_raw_question *question = context;
    if (size < 12 || size > SRV_DNS_PACKET_MAX || srv_dns_u16(packet) != question->id) return false;
    uint16_t flags = srv_dns_u16(packet + 2);
    if (!(flags & 0x8000) || (flags & 0x7840) || srv_dns_u16(packet + 4) != 1) return false;

    struct srv_dns_reader reader = {.packet = packet, .length = size};
    unsigned char name[SRV_DNS_NAME_MAX];
    size_t name_size;
    size_t offset = 12;
    if (!srv_dns_name(&reader, &offset, name, &name_size) ||
        !srv_dns_equal(name, name_size, question->wire_name, question->name_size) ||
        size - offset < 4 || srv_dns_u16(packet + offset) != question->type ||
        srv_dns_u16(packet + offset + 2) != question->klass) {
        return false;
    }

    /* After matching the question, TC is a transport failure even if the
     * truncated record section cannot be parsed. */
    if (flags & 0x0200) return true;
    offset += 4;
    unsigned records = (unsigned)srv_dns_u16(packet + 6) +
        srv_dns_u16(packet + 8) + srv_dns_u16(packet + 10);
    for (unsigned i = 0; i < records; i++) {
        uint16_t type, klass, length;
        size_t data;
        if (!srv_dns_rr(&reader, &offset, name, &name_size, &type, &klass, &data, &length) ||
            (klass == question->klass && !dns_rdata_names(&reader, type, data, data + length))) {
            return false;
        }
    }
    return offset == size;
}

int res_query(const char *name, int klass, int type, unsigned char *answer, int answer_size) {
    unsigned char query[12 + SRV_DNS_NAME_MAX + 4] = {0};
    struct dns_raw_question question = {.wire_name = query + 12};
    resolver_error = NO_RECOVERY;
    if (!name || klass != 1 || type < 1 || type > (int)UINT16_MAX ||
        answer_size < 0 || (!answer && answer_size != 0)) {
        errno = EINVAL;
        return -1;
    }
    if (name[0] == '.' && name[1] == '\0') {
        question.name_size = 1;
    } else if (!srv_dns_text(name, query + 12, &question.name_size)) {
        errno = EINVAL;
        return -1;
    }
    if (srv_random(&question.id, sizeof(question.id), 0) != (long)sizeof(question.id)) {
        errno = EIO;
        return -1;
    }
    question.type = (uint16_t)type;
    question.klass = (uint16_t)klass;
    dns_write_be16(query, question.id);
    dns_write_be16(query + 2, 0x0100);
    dns_write_be16(query + 4, 1);
    size_t end_name = 12 + question.name_size;
    dns_write_be16(query + end_name, question.type);
    dns_write_be16(query + end_name + 2, question.klass);

    unsigned char response[SRV_DNS_PACKET_MAX];
    int size = dns_exchange(query, end_name + 4, response, sizeof(response), dns_accept_raw, &question, NULL);
    if (size < 0) {
        resolver_error = TRY_AGAIN;
        return -1;
    }
    uint16_t flags = srv_dns_u16(response + 2);
    if (flags & 0x0200) {
        resolver_error = TRY_AGAIN;
        errno = EMSGSIZE;
        return -1;
    }
    switch (flags & 15) {
    case 0:
        if (srv_dns_u16(response + 6) == 0) {
            resolver_error = NO_DATA;
            return -1;
        }
        break;
    case 2:  /* SERVFAIL */
        resolver_error = TRY_AGAIN;
        return -1;
    case 3:  /* NXDOMAIN */
        resolver_error = HOST_NOT_FOUND;
        return -1;
    default:
        return -1;
    }
    if (size <= answer_size) memcpy(answer, response, (size_t)size);
    resolver_error = 0;
    return size;
}

int srv_getaddrinfo_trace(const char *node,
    const char *service,
    const struct addrinfo *hints,
    struct addrinfo **res, struct srv_resolver_trace *trace) {
    if (trace) *trace = (struct srv_resolver_trace){0};
    uint16_t port = 0;
    struct in_addr address;
    if (res == 0) return EAI_SERVICE;
    *res = 0;
    if (!parse_service(service, &port)) {
        return hints && (hints->ai_flags & AI_NUMERICSERV) ? EAI_NONAME : EAI_SERVICE;
    }
    int numeric_only = hints != 0 && (hints->ai_flags & AI_NUMERICHOST);
    int family=hints?hints->ai_family:AF_UNSPEC;
    if(family==AF_INET6 || (family==AF_UNSPEC && node && strchr(node,':'))) {
        struct in6_addr v6;
        if(!node) v6=(hints && (hints->ai_flags&AI_PASSIVE))?in6addr_any:in6addr_loopback;
        else if(!numeric_only && (!strcasecmp(node,"localhost") || !strcasecmp(node,"localhost."))) v6=in6addr_loopback;
        else if(inet_pton(AF_INET6,node,&v6)!=1) {
            if(numeric_only || !*node || strchr(node,':') || inet_pton(AF_INET,node,&address)==1 ||
               resolve_dns_udp(node,NULL,&v6,trace)<0) return EAI_NONAME;
        }
        struct addrinfo *ai=calloc(1,sizeof(*ai));
        struct sockaddr_in6 *a=calloc(1,sizeof(*a));
        if(!ai || !a) { free(ai);free(a);return EAI_MEMORY; }
        a->sin6_addr=v6;a->sin6_port=htons(port);a->sin6_family=AF_INET6;
        ai->ai_family=AF_INET6;ai->ai_addr=(struct sockaddr *)a;ai->ai_addrlen=sizeof(*a);
        ai->ai_socktype=hints && hints->ai_socktype?hints->ai_socktype:SOCK_STREAM;
        ai->ai_protocol=hints && hints->ai_protocol?hints->ai_protocol:
            (ai->ai_socktype==SOCK_DGRAM?IPPROTO_UDP:IPPROTO_TCP);
        *res=ai;return 0;
    }
    if (numeric_only && hints->ai_family != AF_UNSPEC && hints->ai_family != AF_INET) {
        return EAI_FAMILY;
    }
    bool dual_lookup=false;
    struct addrinfo six={0};
    if (node == 0 || (!numeric_only && node[0] == '\0')) {
        address.s_addr = 0;
    } else if (!numeric_only && (!strcasecmp(node, "localhost") ||
                                 !strcasecmp(node, "localhost."))) {
        /* Never send the local host name to a network resolver. */
        if (hints && hints->ai_family != AF_UNSPEC && hints->ai_family != AF_INET)
            return EAI_FAMILY;
        address.s_addr = htonl(INADDR_LOOPBACK);
    } else if (inet_pton(AF_INET, node, &address) != 1) {
        if (numeric_only) return EAI_NONAME;
        uint32_t resolved = 0;
        struct in6_addr configured;
        dual_lookup=family==AF_UNSPEC &&
            srv_syscall3(SYS_NET_IPV6,SRV_IP6_ADDRESS,SRV_IP6_PREFIX_ADDR,(long)&configured)==0;
        if(hints) six=*hints;
        six.ai_family=AF_INET6;
        if (resolve_dns_udp(node, &resolved, NULL, trace) == 0) {
            address.s_addr = resolved;
        } else {
            if(dual_lookup && !srv_getaddrinfo_trace(node,service,&six,res,NULL)) return 0;
            dual_lookup=false;
            long result = srv_net_dns(node, &resolved);
            if (trace) {
                trace->kernel_attempted = true;
                trace->kernel_result = result;
            }
            if (result < 0) {
                return result == SRV_ERR_AGAIN ? EAI_AGAIN : EAI_NONAME;
            }
            address.s_addr = srv_ip_to_sockaddr(resolved);
        }
    }

    struct addrinfo *info = calloc(1, sizeof(*info));
    struct sockaddr_in *addr = calloc(1, sizeof(*addr));
    if (info == 0 || addr == 0) {
        free(info);
        free(addr);
        return EAI_MEMORY;
    }
    addr->sin_family = AF_INET;
    addr->sin_port = htons(port);
    addr->sin_addr = address;
    info->ai_family = AF_INET;
    info->ai_socktype = hints != 0 && hints->ai_socktype != 0 ? hints->ai_socktype : SOCK_STREAM;
    info->ai_protocol = hints != 0 && hints->ai_protocol != 0
        ? hints->ai_protocol
        : (info->ai_socktype == SOCK_DGRAM ? IPPROTO_UDP : IPPROTO_TCP);
    info->ai_addrlen = sizeof(*addr);
    info->ai_addr = (struct sockaddr *)addr;
    if(dual_lookup) (void)srv_getaddrinfo_trace(node,service,&six,&info->ai_next,NULL);
    *res = info;
    return 0;
}

int getaddrinfo(const char *node, const char *service,
    const struct addrinfo *hints, struct addrinfo **res) {
    return srv_getaddrinfo_trace(node, service, hints, res, NULL);
}

void freeaddrinfo(struct addrinfo *res) {
    while (res != 0) {
        struct addrinfo *next = res->ai_next;
        free(res->ai_addr);
        free(res);
        res = next;
    }
}

const char *gai_strerror(int errcode) {
    switch (errcode) {
    case 0:
        return "ok";
    case EAI_AGAIN:
        return "temporary resolver failure";
    case EAI_NONAME:
        return "name not found";
    case EAI_FAMILY:
        return "address family not supported";
    case EAI_MEMORY:
        return "out of memory";
    case EAI_SERVICE:
        return "bad service";
    default:
        return "resolver failure";
    }
}

int getnameinfo(const struct sockaddr *addr,
    socklen_t addrlen,
    char *host,
    socklen_t hostlen,
    char *serv,
    socklen_t servlen,
    int flags) {
    (void)flags;
    if(addr && addrlen>=sizeof(struct sockaddr_in6) && addr->sa_family==AF_INET6) {
        const struct sockaddr_in6 *a=(const struct sockaddr_in6 *)addr;
        if(host && !inet_ntop(AF_INET6,&a->sin6_addr,host,hostlen)) return EAI_FAIL;
        if(serv && servlen) snprintf(serv,servlen,"%u",(unsigned)ntohs(a->sin6_port));
        return 0;
    }
    if (addr == 0 || addrlen < sizeof(struct sockaddr_in) || addr->sa_family != AF_INET) {
        return EAI_FAIL;
    }
    const struct sockaddr_in *in = (const struct sockaddr_in *)addr;
    if (host != 0 && hostlen != 0 &&
        inet_ntop(AF_INET, &in->sin_addr, host, hostlen) == 0) {
        return EAI_FAIL;
    }
    if (serv != 0 && servlen != 0) {
        snprintf(serv, servlen, "%u", (unsigned)ntohs(in->sin_port));
    }
    return 0;
}

static struct servent static_service;
static char *service_aliases[] = {0};

struct servent *getservbyname(const char *name, const char *proto) {
    static char service_name[16];
    static char service_proto[8];
    if (name == 0) {
        return 0;
    }
    int port = 0;
    if (strcmp(name, "http") == 0) {
        port = 80;
    } else if (strcmp(name, "https") == 0) {
        port = 443;
    } else if (strcmp(name, "domain") == 0) {
        port = 53;
    } else {
        return 0;
    }
    strncpy(service_name, name, sizeof(service_name) - 1);
    service_name[sizeof(service_name) - 1] = '\0';
    strncpy(service_proto, proto != 0 ? proto : "tcp", sizeof(service_proto) - 1);
    service_proto[sizeof(service_proto) - 1] = '\0';
    static_service.s_name = service_name;
    static_service.s_aliases = service_aliases;
    static_service.s_port = htons((uint16_t)port);
    static_service.s_proto = service_proto;
    return &static_service;
}

int getservbyport_r(int port,
    const char *proto,
    struct servent *result_buf,
    char *buf,
    size_t buflen,
    struct servent **result) {
    if (result == 0 || result_buf == 0 || buf == 0 || buflen < 16) {
        return EINVAL;
    }
    *result = 0;
    const char *name = 0;
    int host_port = ntohs((uint16_t)port);
    if (host_port == 80) {
        name = "http";
    } else if (host_port == 443) {
        name = "https";
    } else if (host_port == 53) {
        name = "domain";
    }
    if (name == 0) {
        return 0;
    }
    strncpy(buf, name, buflen - 1);
    buf[buflen - 1] = '\0';
    result_buf->s_name = buf;
    result_buf->s_aliases = service_aliases;
    result_buf->s_port = port;
    result_buf->s_proto = (char *)(proto != 0 ? proto : "tcp");
    *result = result_buf;
    return 0;
}

unsigned int if_nametoindex(const char *ifname) {
    if(ifname && !strcmp(ifname,"eth1") && secondary_interface()) return 3;
    return !ifname?0u:!strcmp(ifname,"eth0")?1u:!strcmp(ifname,"lo")?2u:0u;
}

char *if_indextoname(unsigned int ifindex, char *ifname) {
    if(ifindex==3 && ifname && secondary_interface()) { strcpy(ifname,"eth1");return ifname; }
    if(ifindex==2 && ifname) { strcpy(ifname,"lo");return ifname; }
    if (ifindex != 1 || ifname == 0) {
        errno = ENODEV;
        return 0;
    }
    strcpy(ifname, "eth0");
    return ifname;
}
