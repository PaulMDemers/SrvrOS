/* Run the shipped userspace code cooperatively with the native owner. Only
 * process scheduling and FD/syscall marshalling are supplied by this fixture. */
#include "../userspace/init/netgear_trial.h"

static ucontext_t netgear_owner_context, netgear_child_context;
static unsigned char netgear_child_stack[128 * 1024];
static bool netgear_child_exited;
static int netgear_child_result;
static uint64_t netgear_socket;

static void netgear_fixture_child(void) {
    netgear_child_result = netgear_trial_main();
    netgear_child_exited = true;
}

static bool netgear_fixture_begin(void) {
    assert(!getcontext(&netgear_child_context));
    netgear_child_context.uc_link = &netgear_owner_context;
    netgear_child_context.uc_stack.ss_sp = netgear_child_stack;
    netgear_child_context.uc_stack.ss_size = sizeof netgear_child_stack;
    makecontext(&netgear_child_context, netgear_fixture_child, 0);
    return true;
}

static bool netgear_fixture_run(void) {
    if (!netgear_child_exited)
        assert(!swapcontext(&netgear_owner_context, &netgear_child_context));
    return !netgear_child_exited;
}

long srv_sleep_ticks(uint64_t count) {
    assert(count == 1);
    if(bu_test_replug_check)scheduler_wait_timeout(NULL,NULL,NULL,0);
    else assert(!swapcontext(&netgear_child_context, &netgear_owner_context));
    return 0;
}

long srv_monotonic_us(void) { return (long)timer_monotonic_us(); }

long srv_wifi_snapshot(uint64_t owner, struct srv_wifi_snapshot *snapshot) {
    return wifi_service_snapshot(owner, snapshot);
}

long srv_wifi_connect(const struct srv_wifi_select *request) {
    if (request->generation == 2) {
        assert(!ap.count && stack5_peer_generation(1));
        memset(&ap, 0, sizeof ap);
    }
    return wifi_service_request(SRV_WIFI_CONNECT, request);
}

long srv_wifi_disconnect(const struct srv_wifi_select *request) {
    struct srv_net_status_info status;
    assert(!netgear_socket && !net_status_info(&status) && !status.tcp_connection_count);
    if (netgear_auto_case == 1) assert(ap.closed && ap.icmp == 1 && ap.dns == 1);
    return wifi_service_request(SRV_WIFI_DISCONNECT, request);
}

long srv_net_status_info(struct srv_net_status_info *status) {
    return net_status_info(status);
}

long srv_net_ping(uint32_t ip, uint16_t sequence, uint64_t ticks, uint64_t *elapsed) {
    return net_ping(ip, sequence, ticks, elapsed);
}

long srv_net_dns(const char *name, uint32_t *ip) {
    if (netgear_auto_case == 2 && bu_ip.generation == 1) ap.case_id = 59;
    return net_dns_resolve(name, ip);
}

long srv_net_connect(uint32_t ip, uint16_t port, uint64_t flags) {
    assert(!netgear_socket && flags == SRV_FD_NONBLOCK);
    int64_t handle = net_connect(ip, port, true);
    if (handle < 0) return handle;
    netgear_socket = (uint64_t)handle;
    return 3;
}

long srv_net_error(int fd) {
    assert(fd == 3 && netgear_socket);
    return net_error(netgear_socket);
}

long srv_net_respond_try(int fd, const void *buffer, size_t size) {
    assert(fd == 3 && netgear_socket);
    return net_respond_try_checked(netgear_socket, buffer, size, NULL);
}

long srv_socket_try_io(int fd, uint64_t operation, void *buffer, size_t size,
                       struct srv_socket_peer *peer) {
    assert(!peer);
    if (fd == -1 && operation == SRV_SOCKET_TCP_SEND_TRY)
        return SRV_SOCKET_TCP_TRY_ABI_VERSION;
    assert(fd == 3 && netgear_socket && operation == SRV_SOCKET_RECV);
    return net_read(netgear_socket, buffer, size, true);
}

long srv_close(int fd) {
    assert(fd == 3 && netgear_socket);
    long result = net_close(netgear_socket);
    netgear_socket = 0;
    return result;
}
