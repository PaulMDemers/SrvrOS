#include "netgear_trial.h"
#include "http_trial.h"
#include <srvros/sys.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#define LINK_WAIT_US 30000000
#define TCP_RETIRE_US 8000000

static const char host[] = "example.com";

enum trial_state { DISCOVERED, CONNECTED, REARMED, TIMED_OUT };

static bool tick_before(long deadline) {
    long now = srv_monotonic_us();
    return now >= 0 && now < deadline && srv_sleep_ticks(1) == 0;
}

static enum trial_state wait_state(struct srv_wifi_snapshot *snapshot,
                                   uint64_t owner, uint64_t generation) {
    long start = srv_monotonic_us();
    if (start < 0 || start > INT64_MAX - LINK_WAIT_US) return TIMED_OUT;
    do {
        if (srv_wifi_snapshot(owner, snapshot) == SRV_WIFI_OK &&
            (snapshot->flags & (SRV_WIFI_READY | SRV_WIFI_CONTROL)) ==
                (SRV_WIFI_READY | SRV_WIFI_CONTROL)) {
            if (!owner && !strcmp(snapshot->adapter, "Netgear USB Wi-Fi"))
                return DISCOVERED;
            if (owner && snapshot->owner == owner) {
                if (snapshot->generation == generation &&
                    (snapshot->flags & SRV_WIFI_CONNECTED)) return CONNECTED;
                if (snapshot->generation == generation + 1 &&
                    (snapshot->flags & SRV_WIFI_DISCONNECTED)) return REARMED;
                if (snapshot->flags & SRV_WIFI_CLOSED) break;
            }
        }
    } while (tick_before(start + LINK_WAIT_US));
    return TIMED_OUT;
}

static bool make_request(const struct srv_wifi_snapshot *snapshot,
                         struct srv_wifi_select *request) {
    if (!snapshot->owner || !snapshot->generation ||
        snapshot->generation >= UINT64_MAX - 1 || snapshot->count != 1 ||
        !(snapshot->row[0].flags & SRV_WIFI_ROW_SELECTABLE)) return false;
    *request = (struct srv_wifi_select){
        .version = SRV_WIFI_VERSION, .size = sizeof(*request),
        .owner = snapshot->owner, .generation = snapshot->generation,
        .index = snapshot->row[0].index
    };
    return true;
}

static bool wait_tcp_retired(void) {
    long start = srv_monotonic_us();
    if (start < 0 || start > INT64_MAX - TCP_RETIRE_US) return false;
    do {
        struct srv_net_status_info status = {0};
        if (srv_net_status_info(&status) != 0 || !status.worker_started) return false;
        if (!status.tcp_connection_count && !status.pending_count) return true;
    } while (tick_before(start + TCP_RETIRE_US));
    return false;
}

struct netgear_checks {
    bool dhcp, ping, dns, http_attempted, tcp_retired;
    unsigned http_status;
};

static struct netgear_checks run_checks(uint16_t sequence) {
    struct netgear_checks result = {0};
    struct srv_net_status_info net = {0};
    uint32_t ip = 0;
    result.dhcp = srv_net_status_info(&net) == 0 && net.initialized &&
        net.worker_started && net.dhcp_configured && net.local_ip && net.router_ip;
    result.ping = result.dhcp && srv_net_ping(net.router_ip, sequence, 200, NULL) == 0;
    result.dns = result.dhcp && srv_net_dns(host, &ip) == 0 && ip != 0;
    /* Keep the independent DNS verdict if a fresh lookup lets HTTP run. */
    if (result.dhcp && !result.dns) {
        ip = 0;
        if (srv_net_dns(host, &ip) != 0) ip = 0;
    }
    result.http_attempted = ip != 0;
    result.http_status = trial_http_get(ip, NULL, NULL);
    result.tcp_retired = wait_tcp_retired();
    return result;
}

static bool checks_passed(const struct netgear_checks *result) {
    return result->dhcp && result->ping && result->dns &&
        result->http_status == 200 && result->tcp_retired;
}

int netgear_replug_check_main(void) {
    struct srv_wifi_snapshot snapshot;
    if (srv_wifi_snapshot(0, &snapshot) != SRV_WIFI_OK ||
        strcmp(snapshot.adapter, "Netgear USB Wi-Fi") || snapshot.generation < 2 ||
        !(snapshot.flags & (SRV_WIFI_CONNECTED | SRV_WIFI_DISCONNECTING))) {
        puts("netgear-replug-checks: replacement connection unavailable");
        return 2;
    }
    struct netgear_checks result = run_checks(2);
    printf("netgear-replug-checks: generation=%llu dhcp=%u ping=%u dns=%u http_attempted=%u http_status=%u tcp_retired=%u\n",
           (unsigned long long)snapshot.generation, (unsigned)result.dhcp,
           (unsigned)result.ping, (unsigned)result.dns, (unsigned)result.http_attempted,
           result.http_status, (unsigned)result.tcp_retired);
    return checks_passed(&result) ? 0 : 1;
}

int netgear_trial_main(void) {
    struct srv_wifi_snapshot snapshot;
    unsigned completed = 0, passed = 0;
    puts("netgear-auto: beginning two Connect and Disconnect cycles");
    if (wait_state(&snapshot, 0, 0) != DISCOVERED) goto finished;
    for (unsigned cycle = 1; cycle <= 2; cycle++) {
        struct srv_wifi_select request;
        enum trial_state state = TIMED_OUT;
        for (unsigned attempt = 1; attempt <= 2; attempt++) {
            if (!make_request(&snapshot, &request)) break;
            printf("netgear-auto-connect: cycle=%u attempt=%u generation=%llu\n",
                   cycle, attempt, (unsigned long long)request.generation);
            if (srv_wifi_connect(&request) != SRV_WIFI_OK) break;
            state = wait_state(&snapshot, request.owner, request.generation);
            if (state != REARMED) break;
        }
        if (state != CONNECTED) {
            printf("netgear-auto-connection-failed: cycle=%u state=%u\n", cycle, state);
            break;
        }
        puts("netgear-auto: checking gateway, DNS and HTTP");
        struct netgear_checks result = run_checks((uint16_t)cycle);
        printf("netgear-auto-checks: cycle=%u generation=%llu dhcp=%u ping=%u dns=%u http_attempted=%u http_status=%u tcp_retired=%u\n",
               cycle, (unsigned long long)request.generation, (unsigned)result.dhcp,
               (unsigned)result.ping, (unsigned)result.dns, (unsigned)result.http_attempted,
               result.http_status, (unsigned)result.tcp_retired);
        puts("netgear-auto: disconnecting");
        request.index = SRV_WIFI_NONE;
        bool disconnected = srv_wifi_disconnect(&request) == SRV_WIFI_OK &&
            wait_state(&snapshot, request.owner, request.generation) == REARMED;
        printf("netgear-auto-disconnect: cycle=%u generation=%llu verified=%u\n",
               cycle, (unsigned long long)request.generation, (unsigned)disconnected);
        if (!disconnected) break;
        completed++;
        if (checks_passed(&result)) passed++;
    }
finished:
    printf("netgear-auto-final: cycles=%u passed=%u\n", completed, passed);
    return passed == 2 ? 0 : 1;
}
