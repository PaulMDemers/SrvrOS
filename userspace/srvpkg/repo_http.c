/* Local reference mirror transport. Only fixed paths, numeric IPv4 origins,
 * status 200, and a bounded Content-Length. No redirects or transfer coding. */
#define _DEFAULT_SOURCE
#include "repository.h"

#include <arpa/inet.h>
#include <errno.h>
#include <poll.h>
#include <stdio.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>

static int address(const char *origin, struct sockaddr_in *addr) {
    if (strncmp(origin, "http://", 7) || strlen(origin) >= REPO_ORIGIN) return 0;
    const char *host = origin + 7, *colon = strchr(host, ':');
    char ip[INET_ADDRSTRLEN];
    if (!colon || colon == host || (size_t)(colon - host) >= sizeof(ip)) return 0;
    memcpy(ip, host, (size_t)(colon - host));
    ip[colon - host] = 0;
    unsigned port = 0;
    for (const char *p = colon + 1; *p; p++) {
        if (*p < '0' || *p > '9') return 0;
        port = port * 10 + (*p - '0');
        if (port > 65535) return 0;
    }
    addr->sin_family = AF_INET;
    addr->sin_port = htons((uint16_t)port);
    return port && inet_pton(AF_INET, ip, &addr->sin_addr) == 1;
}

int repo_origin_valid(const char *origin) {
    struct sockaddr_in addr = {0};
    return address(origin, &addr);
}

static size_t content_length(char *header, size_t limit) {
    if (strncmp(header, "HTTP/1.0 200 ", 13) && strncmp(header, "HTTP/1.1 200 ", 13)) return 0;
    char *p = strstr(header, "\r\n");
    size_t size = 0;
    if (!p) return 0;
    for (p += 2; *p; p += 2) {
        char *end = strstr(p, "\r\n");
        if (!end) return 0;
        if (end == p) return size;
        *end = 0;
        char *colon = strchr(p, ':');
        if (!colon || colon == p) return 0;
        *colon = 0;
        if (!strcasecmp(p, "Transfer-Encoding") || !strcasecmp(p, "Content-Encoding")) return 0;
        if (!strcasecmp(p, "Content-Length")) {
            if (size) return 0;
            p = colon + 1;
            while (*p == ' ' || *p == '\t') p++;
            for (; *p; p++) {
                if (*p < '0' || *p > '9') return 0;
                size = size * 10 + (*p - '0');
                if (size > limit) return 0;
            }
            if (!size) return 0;
        }
        p = end;
    }
    return 0;
}

static ssize_t receive(int fd, void *data, size_t length, time_t deadline) {
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) || now.tv_sec >= deadline) return -1;
    struct pollfd wait = {.fd = fd, .events = POLLIN};
    if (poll(&wait, 1, 10000) <= 0) return -1;
    return recv(fd, data, length > 16384 ? 16384 : length, 0);
}

static size_t response(int fd, unsigned char *out, size_t limit) {
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now)) return 0;
    time_t deadline = now.tv_sec + 120;
    char header[4097], *body;
    size_t used = 0;
    do {
        ssize_t count = receive(fd, header + used, sizeof(header) - 1 - used, deadline);
        if (count <= 0) return 0;
        used += (size_t)count;
        header[used] = 0;
        body = strstr(header, "\r\n\r\n");
        if (!body && used == sizeof(header) - 1) return 0;
    } while (!body);
    body += 4;
    size_t length = content_length(header, limit);
    size_t have = used - (size_t)(body - header);
    if (!length || have > length) return 0;
    memcpy(out, body, have);
    while (have < length) {
        ssize_t count = receive(fd, out + have, length - have, deadline);
        if (count <= 0) return 0;
        have += (size_t)count;
    }
    return length;
}

size_t repo_get(const char *origin, const char *path, unsigned char *out, size_t limit) {
    struct sockaddr_in addr = {0};
    if (!address(origin, &addr)) return 0;
    char request[256];
    int n = snprintf(request, sizeof(request), "GET /%s HTTP/1.0\r\nHost: %s\r\nConnection: close\r\n\r\n",
                     path, origin + 7);
    if (n <= 0 || (size_t)n >= sizeof(request)) return 0;
    int fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (fd < 0) return 0;
    size_t result = 0;
    if (!connect(fd, (struct sockaddr *)&addr, sizeof(addr))) {
        int sent = 0;
        while (sent < n) {
            ssize_t count = send(fd, request + sent, (size_t)(n - sent), MSG_NOSIGNAL);
            if (count < 0 && errno == EINTR) continue;
            if (count <= 0) break;
            sent += (int)count;
        }
        if (sent == n) result = response(fd, out, limit);
    }
    close(fd);
    return result;
}
