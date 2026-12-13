#ifndef SRVROS_RESOLVER_TRACE_H
#define SRVROS_RESOLVER_TRACE_H

#include <stdbool.h>
#include <stdint.h>

struct addrinfo;

enum { SRV_RESOLVER_SEND_LIMIT = 3 };

struct srv_resolver_trace {
    uint32_t server_address; /* Network byte order. */
    unsigned query_bytes;
    unsigned send_count;
    struct {
        long result;
        int error;
    } sends[SRV_RESOLVER_SEND_LIMIT];
    unsigned replies;
    int socket_error;
    int exchange_error;
    long kernel_result;
    bool socket_opened;
    bool reply_accepted;
    bool kernel_attempted;
};

/* Same resolution as getaddrinfo, with diagnostics scoped to this call. */
int srv_getaddrinfo_trace(const char *node, const char *service,
    const struct addrinfo *hints, struct addrinfo **result, struct srv_resolver_trace *trace);

#endif
