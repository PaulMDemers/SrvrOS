#include "edimax_trial.h"
#include <srvros/sys.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

enum { WIFI_WAIT_US = 30000000, HTTP_WAIT_US = 25000000, RETIRE_WAIT_US = 8000000 };

static long deadline_after(long interval) {
    long now = srv_monotonic_us();
    return now >= 0 && now <= INT64_MAX - interval ? now + interval : -1;
}

static bool wait_turn(long deadline) {
    long now = srv_monotonic_us();
    return now >= 0 && now < deadline && srv_sleep_ticks(1) == 0;
}

static bool wait_wifi(struct srv_wifi_snapshot *snapshot, uint64_t owner,
                      uint64_t generation, uint32_t flags) {
    long deadline = deadline_after(WIFI_WAIT_US);
    do {
        if (srv_wifi_snapshot(owner, snapshot) != SRV_WIFI_OK) continue;
        if (snapshot->flags & SRV_WIFI_FAILED) return false;
        if ((snapshot->flags & flags) == flags &&
            (owner ? snapshot->owner == owner && snapshot->generation == generation :
                     !strcmp(snapshot->adapter, "Edimax USB Wi-Fi"))) return true;
        if (snapshot->flags & SRV_WIFI_CLOSED) return false;
    } while (wait_turn(deadline));
    return false;
}

static bool wait_child(long child, long interval, uint64_t *status) {
    long deadline = deadline_after(interval);
    do {
        long waited = srv_wait((uint64_t)child, status, SRV_WAIT_NOHANG);
        if (waited == child) return true;
        if (waited < 0) return false;
    } while (wait_turn(deadline));
    return false;
}

static bool http_200(const char *path) {
    char bytes[4096];
    int fd = open(path, O_RDONLY);
    if (fd < 0) return false;
    ssize_t count = read(fd, bytes, sizeof(bytes) - 1);
    close(fd);
    if (count < 13) return false;
    bytes[count] = 0;
    const char *body = strstr(bytes, "\r\n\r\n");
    return (!strncmp(bytes, "HTTP/1.0 200 ", 13) || !strncmp(bytes, "HTTP/1.1 200 ", 13)) &&
           body && body + 4 < bytes + count;
}

static bool wait_tcp_retired(void) {
    long deadline = deadline_after(RETIRE_WAIT_US);
    do {
        struct srv_net_status_info net;
        if (srv_net_status_info(&net) != 0 || !net.worker_started) return false;
        if (!net.tcp_connection_count && !net.pending_count) return true;
    } while (wait_turn(deadline));
    return false;
}

static bool run_http(unsigned cycle, uint64_t generation, uint64_t tag) {
    char path[112];
    snprintf(path, sizeof(path), "/work/srvros-work/edimax-release-http-%llu-%u.txt",
        (unsigned long long)tag, cycle);
    int fd = open(path, O_CREAT | O_EXCL | O_WRONLY, 0600);
    long child = fd < 0 ? -1 : srv_spawn_bg_args_fds("/fat/bin/httpget", "example.com /", 0, fd);
    if (fd >= 0) close(fd);
    uint64_t status = 1;
    bool exited = child > 0 && wait_child(child, HTTP_WAIT_US, &status);
    if (child > 0 && !exited) {
        (void)srv_kill(child);
        (void)wait_child(child, RETIRE_WAIT_US, &status);
    }
    bool http = exited && !status && http_200(path);
    bool retired = wait_tcp_retired();
    printf("edimax-release-http: cycle=%u generation=%llu exited=%u status=%llu http_200=%u tcp_retired=%u path=%s\n",
        cycle, (unsigned long long)generation, (unsigned)exited, (unsigned long long)status,
        (unsigned)http, (unsigned)retired, path);
    return http && retired;
}

int edimax_http_trial_main(void) {
    struct srv_wifi_snapshot snapshot;
    unsigned passed = 0, disconnected = 0;
    long tag = srv_monotonic_us();
    puts("Edimax Demers5 release check. Two connections and HTTP requests, then automatic return.");
    if (tag < 0 || !wait_wifi(&snapshot, 0, 0, SRV_WIFI_READY | SRV_WIFI_CONTROL)) goto finished;
    for (unsigned cycle = 1; cycle <= 2; cycle++) {
        if (!snapshot.owner || !snapshot.generation || snapshot.generation >= UINT64_MAX - 1 ||
            snapshot.count != 1 || !(snapshot.row[0].flags & SRV_WIFI_ROW_SELECTABLE) ||
            strcmp(snapshot.row[0].name, "Demers5")) break;
        struct srv_wifi_select request = {.version=SRV_WIFI_VERSION, .size=sizeof(request),
            .owner=snapshot.owner, .generation=snapshot.generation, .index=snapshot.row[0].index};
        printf("edimax-release-connect: cycle=%u generation=%llu\n", cycle,
            (unsigned long long)request.generation);
        if (srv_wifi_connect(&request) != SRV_WIFI_OK ||
            !wait_wifi(&snapshot, request.owner, request.generation, SRV_WIFI_CONNECTED)) break;
        struct srv_net_status_info net;
        bool dhcp = srv_net_status_info(&net)==0 && net.worker_started && net.dhcp_configured &&
                    net.local_ip && net.router_ip;
        bool ping = dhcp && srv_net_ping(net.router_ip, (uint16_t)(0x4500 + cycle), 200, NULL)==0;
        bool http = run_http(cycle, request.generation, (uint64_t)tag);
        printf("edimax-release-network: cycle=%u dhcp=%u ping=%u\n", cycle, (unsigned)dhcp, (unsigned)ping);
        request.index = SRV_WIFI_NONE;
        uint64_t next = request.generation + (cycle==1);
        bool retired = srv_wifi_disconnect(&request)==SRV_WIFI_OK &&
            wait_wifi(&snapshot, request.owner, next, cycle==1?SRV_WIFI_DISCONNECTED:SRV_WIFI_CLOSED);
        printf("edimax-release-disconnect: cycle=%u verified=%u\n", cycle, (unsigned)retired);
        if (!retired) break;
        disconnected++;
        if (ping && http) passed++;
    }
finished:
    printf("edimax-release-final: disconnected=%u passed=%u\n", disconnected, passed);
    return passed == 2 ? 0 : 1;
}
