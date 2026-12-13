#include "wifi_exact.h"
#include <arpa/inet.h>
#include <errno.h>
#include <netdb.h>
#include <stdio.h>
#include <string.h>
#include <srvros/resolver_trace.h>
#include <sys/socket.h>
#include <unistd.h>

static void usage(void) {
    puts("usage: httpget host [path [port]]");
    puts("       httpget --resolver-trial");
}

static void print_resolver_trace(const struct srv_resolver_trace *trace, int result) {
    char server[INET_ADDRSTRLEN];
    const char *address = inet_ntop(AF_INET, &trace->server_address, server, sizeof(server));
    printf("httpget-resolver: host=example.com server=%s query_bytes=%u opened=%d socket_errno=%d\n",
        address ? address : "unknown", trace->query_bytes, trace->socket_opened, trace->socket_error);
    for (unsigned i = 0; i < trace->send_count; i++) {
        printf("httpget-resolver-send: attempt=%u bytes=%ld errno=%d\n",
            i + 1, trace->sends[i].result, trace->sends[i].error);
    }
    printf("httpget-resolver-result: replies=%u accepted=%d exchange_errno=%d kernel_attempted=%d kernel_result=%ld gai=%d\n",
        trace->replies, trace->reply_accepted, trace->exchange_error, trace->kernel_attempted, trace->kernel_result, result);
    fflush(stdout);
}

static int write_all(int fd, const char *buffer, size_t length) {
    size_t offset = 0;
    while (offset < length) {
        ssize_t written = write(fd, buffer + offset, length - offset);
        if (written <= 0) {
            return -1;
        }
        offset += (size_t)written;
    }
    return 0;
}

static int request(int fd, const char *host, const char *path, const char *port) {
    if (write_all(fd, "GET ", 4) < 0 ||
        write_all(fd, path, strlen(path)) < 0 ||
        write_all(fd, " HTTP/1.0\r\nHost: ", 17) < 0 ||
        write_all(fd, host, strlen(host)) < 0 ||
        (strcmp(port, "80") != 0 &&
         (write_all(fd, ":", 1) < 0 || write_all(fd, port, strlen(port)) < 0)) ||
        write_all(fd, "\r\nConnection: close\r\n\r\n", 23) < 0) {
        return -1;
    }
    return 0;
}

int main(int argc, char **argv) {
    if (argc > 1 && (strcmp(argv[1], "--wifi-exact") == 0 || strcmp(argv[1], "--wifi-preflight") == 0)) return wifi_exact_main(argc, argv);
    const char *host;
    const char *path;
    struct addrinfo hints;
    struct addrinfo *info = 0;
    int fd = -1;
    int gai;

    if (argc > 1 && (strcmp(argv[1], "--help") == 0 || strcmp(argv[1], "-h") == 0)) {
        usage();
        return 0;
    }
    if (argc < 2 || argc > 4) {
        usage();
        return 2;
    }
    bool resolver_trial = !strcmp(argv[1], "--resolver-trial");
    if (resolver_trial && argc != 2) { usage(); return 2; }
    host = resolver_trial ? "example.com" : argv[1];
    path = argc >= 3 ? argv[2] : "/";
    if (path[0] == '\0') {
        path = "/";
    }

    const char *port = argc == 4 ? argv[3] : "80";
    unsigned port_number = 0;
    for (const char *p = port; *p; p++) {
        if (*p < '0' || *p > '9' || port_number > 6553) {
            usage(); return 2;
        }
        port_number = port_number * 10 + (unsigned)(*p - '0');
    }
    if (!port_number || port_number > 65535) { usage(); return 2; }

    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;
    if (resolver_trial) {
        struct srv_resolver_trace trace;
        gai = srv_getaddrinfo_trace(host, port, &hints, &info, &trace);
        print_resolver_trace(&trace, gai);
    } else {
        gai = getaddrinfo(host, port, &hints, &info);
    }
    if (gai != 0) {
        printf("httpget: resolve failed: %s\n", gai_strerror(gai));
        return 1;
    }

    fd = socket(info->ai_family, info->ai_socktype, info->ai_protocol);
    if (fd < 0) {
        perror("httpget: socket");
        freeaddrinfo(info);
        return 1;
    }
    if (connect(fd, info->ai_addr, info->ai_addrlen) < 0) {
        perror("httpget: connect");
        close(fd);
        freeaddrinfo(info);
        return 1;
    }
    freeaddrinfo(info);

    if (request(fd, host, path, port) < 0) {
        perror("httpget: write");
        close(fd);
        return 1;
    }

    for (;;) {
        char buffer[512];
        ssize_t count = recv(fd, buffer, sizeof(buffer), 0);
        if (count < 0) {
            perror("httpget: read");
            close(fd);
            return 1;
        }
        if (count == 0) {
            break;
        }
        if (write_all(1, buffer, (size_t)count) < 0) {
            close(fd);
            return 1;
        }
    }

    close(fd);
    return 0;
}
