#include "http_trial.h"
#include <srvros/sys.h>
#include <stdbool.h>
#include <string.h>

#define HTTP_WAIT_US 8000000
#define HTTP_LIMIT (256u * 1024u)

static bool tick_before(long deadline) {
    long now = srv_monotonic_us();
    return now >= 0 && now < deadline && srv_sleep_ticks(1) == 0;
}

/* Require HTTP 200, a complete header, body bytes and actual TCP EOF. */
static unsigned http_result(int fd, long deadline, void (*during)(void *), void *context) {
    static const char request[] =
        "GET / HTTP/1.0\r\nHost: example.com\r\nConnection: close\r\n\r\n";
    static const char delimiter[] = "\r\n\r\n";
    char status[13];
    size_t sent = 0, received = 0, header_end = 0, matched = 0;
    do {
        long error = srv_net_error(fd);
        if (error == SRV_NETERR_NONE) break;
        if (error != SRV_NETERR_INPROGRESS || !tick_before(deadline)) return 0;
    } while (true);
    while (sent < sizeof(request) - 1) {
        size_t remaining = sizeof(request) - 1 - sent;
        long count = srv_net_respond_try(fd, request + sent, remaining);
        if (count != SRV_ERR_AGAIN) {
            if (count <= 0 || (size_t)count > remaining) return 0;
            sent += (size_t)count;
            if (sent == sizeof(request) - 1 && during) during(context);
        }
        if (!tick_before(deadline)) return 0;
    }
    do {
        char bytes[512];
        long count = srv_socket_try_io(fd, SRV_SOCKET_RECV, bytes, sizeof(bytes), NULL);
        if (count == SRV_ERR_AGAIN) continue;
        if (count < 0 || (size_t)count > sizeof(bytes)) return 0;
        if (!count) {
            bool valid = header_end && received > header_end &&
                (!memcmp(status, "HTTP/1.0 ", 9) || !memcmp(status, "HTTP/1.1 ", 9)) &&
                status[9] >= '1' && status[9] <= '5' &&
                status[10] >= '0' && status[10] <= '9' &&
                status[11] >= '0' && status[11] <= '9' &&
                (status[12] == ' ' || status[12] == '\r') &&
                srv_net_error(fd) == SRV_NETERR_NONE;
            return valid ? (unsigned)((status[9] - '0') * 100 +
                (status[10] - '0') * 10 + status[11] - '0') : 0;
        }
        if ((size_t)count > HTTP_LIMIT - received) return 0;
        for (size_t i = 0; i < (size_t)count; i++) {
            char byte = bytes[i];
            if (received < sizeof(status)) status[received] = byte;
            received++;
            if (!header_end) {
                matched = byte == delimiter[matched] ? matched + 1 : (size_t)(byte == '\r');
                if (matched == sizeof(delimiter) - 1 && received > sizeof(status))
                    header_end = received;
                if (matched == sizeof(delimiter) - 1) matched = 0;
                if (!header_end && received == 8192) return 0;
            }
        }
    } while (tick_before(deadline));
    return 0;
}

unsigned trial_http_get(uint32_t ip, void (*during)(void *), void *context) {
    if (!ip || srv_socket_try_io(-1, SRV_SOCKET_TCP_SEND_TRY, NULL, 0, NULL) !=
        SRV_SOCKET_TCP_TRY_ABI_VERSION) return 0;
    long start = srv_monotonic_us();
    if (start < 0 || start > INT64_MAX - HTTP_WAIT_US) return 0;
    long fd = srv_net_connect(ip, 80, SRV_FD_NONBLOCK);
    if (fd < 0) return 0;
    unsigned result = http_result((int)fd, start + HTTP_WAIT_US, during, context);
    return srv_close((int)fd) == 0 ? result : 0;
}

/* Separate Home client. Success requires an actual DNS result, HTTP
 * 200 with body bytes, remote EOF and a successful descriptor close. */
int air_home_http_main(void) {
    uint32_t ip=0;
    if(srv_net_dns("example.com",&ip) || !ip)return 2;
    return trial_http_get(ip,NULL,NULL)==200?0:3;
}
