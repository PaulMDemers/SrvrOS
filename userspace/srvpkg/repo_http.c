/* Fetch only repository-controlled paths. Plain HTTP is retained for local
 * IPv4 development mirrors. HTTPS requires a verified chain to a system or explicit CA. */
#define _DEFAULT_SOURCE
#include "repository.h"

#include <arpa/inet.h>
#include <errno.h>
#include <netdb.h>
#include <poll.h>
#include <stdlib.h>
#include <stdio.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>

#ifdef SRVPKG_TLS
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/entropy.h>
#include <mbedtls/ssl.h>
#include <psa/crypto.h>
#endif

struct endpoint {
    char host[254];
    const char *port, *authority;
    int secure;
};

static int dns_name(const char *host) {
    int letters = 0;
    unsigned label = 0;
    for (const char *p = host; *p; p++) {
        if (*p == '.') {
            if (!label || p[-1] == '-') return 0;
            label = 0;
            continue;
        }
        if ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z')) letters = 1;
        else if ((*p < '0' || *p > '9') && (*p != '-' || !label)) return 0;
        if (++label > 63) return 0;
    }
    return letters && label && host[strlen(host) - 1] != '-';
}

static int endpoint(const char *origin, struct endpoint *ep) {
    ep->secure = !strncmp(origin, "https://", 8);
    if ((!ep->secure && strncmp(origin, "http://", 7)) || strlen(origin) >= REPO_ORIGIN) return 0;
    ep->authority = origin + (ep->secure ? 8 : 7);
    const char *colon = strchr(ep->authority, ':');
    if (!colon && !ep->secure) return 0;
    size_t n = colon ? (size_t)(colon - ep->authority) : strlen(ep->authority);
    if (!n || n >= sizeof(ep->host)) return 0;
    memcpy(ep->host, ep->authority, n);
    ep->host[n] = 0;
    ep->port = colon ? colon + 1 : "443";
    unsigned port = 0;
    for (const char *p = ep->port; *p; p++) {
        if (*p < '0' || *p > '9') return 0;
        port = port * 10 + (*p - '0');
        if (port > 65535) return 0;
    }
    struct in_addr ip;
    return port && (inet_pton(AF_INET, ep->host, &ip) == 1 || (ep->secure && dns_name(ep->host)));
}

int repo_origin_valid(const char *origin) {
    struct endpoint ep;
    return endpoint(origin, &ep);
}

struct connection {
    int fd;
    time_t deadline;
#ifdef SRVPKG_TLS
    int secure;
    mbedtls_ssl_context ssl;
    mbedtls_ssl_config config;
    mbedtls_x509_crt chain;
    mbedtls_entropy_context entropy;
    mbedtls_ctr_drbg_context rng;
#endif
};

static int send_bytes(void *context, const unsigned char *data, size_t length) {
    struct connection *c = context;
    ssize_t n;
    do { n = send(c->fd, data, length, MSG_NOSIGNAL); } while (n < 0 && errno == EINTR);
    return (int)n;
}

static int receive_bytes(void *context, unsigned char *data, size_t length) {
    struct connection *c = context;
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) || now.tv_sec >= c->deadline) return -1;
    struct pollfd wait = {.fd = c->fd, .events = POLLIN};
    if (poll(&wait, 1, 10000) <= 0) return -1;
    return (int)recv(c->fd, data, length, 0);
}

#ifdef SRVPKG_TLS
static int handshake(struct connection *c, const char *hostname, const char *pem) {
    mbedtls_ssl_init(&c->ssl);
    mbedtls_ssl_config_init(&c->config);
    mbedtls_x509_crt_init(&c->chain);
    mbedtls_entropy_init(&c->entropy);
    mbedtls_ctr_drbg_init(&c->rng);
    if (time(NULL) <= 0 || psa_crypto_init() ||
        mbedtls_ctr_drbg_seed(&c->rng, mbedtls_entropy_func, &c->entropy, NULL, 0) ||
        mbedtls_ssl_config_defaults(&c->config, MBEDTLS_SSL_IS_CLIENT,
                                    MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT) ||
        mbedtls_x509_crt_parse(&c->chain, (const unsigned char *)pem, strlen(pem) + 1)) return 0;
    mbedtls_ssl_conf_rng(&c->config, mbedtls_ctr_drbg_random, &c->rng);
    mbedtls_ssl_conf_authmode(&c->config, MBEDTLS_SSL_VERIFY_REQUIRED);
    mbedtls_ssl_conf_ca_chain(&c->config, &c->chain, NULL);
    if (mbedtls_ssl_setup(&c->ssl, &c->config) || mbedtls_ssl_set_hostname(&c->ssl, hostname)) return 0;
    mbedtls_ssl_set_bio(&c->ssl, c, send_bytes, receive_bytes, NULL);
    return !mbedtls_ssl_handshake(&c->ssl) && !mbedtls_ssl_get_verify_result(&c->ssl);
}

static void release_tls(struct connection *c) {
    mbedtls_ssl_free(&c->ssl);
    mbedtls_ssl_config_free(&c->config);
    mbedtls_x509_crt_free(&c->chain);
    mbedtls_ctr_drbg_free(&c->rng);
    mbedtls_entropy_free(&c->entropy);
    mbedtls_psa_crypto_free();
}
#endif

int repo_ca_valid(const char *pem) {
#ifdef SRVPKG_TLS
    mbedtls_x509_crt chain;
    mbedtls_x509_crt_init(&chain);
    int ok = !psa_crypto_init() &&
        !mbedtls_x509_crt_parse(&chain, (const unsigned char *)pem, strlen(pem) + 1);
    const char *p = pem;
    for (const mbedtls_x509_crt *cert = &chain; ok && cert; cert = cert->next) {
        const char *end = strstr(p, "-----END CERTIFICATE-----\n");
        if (!end || strncmp(p, "-----BEGIN CERTIFICATE-----\n", 28) ||
            !mbedtls_x509_crt_get_ca_istrue(cert) ||
            mbedtls_x509_crt_check_key_usage(cert, MBEDTLS_X509_KU_KEY_CERT_SIGN)) {
            ok = 0;
            break;
        }
        p = end + strlen("-----END CERTIFICATE-----\n");
    }
    mbedtls_x509_crt_free(&chain);
    mbedtls_psa_crypto_free();
    return ok && !*p;
#else
    (void)pem;
    return 0;
#endif
}

static int receive(struct connection *c, void *data, size_t length) {
    if (length > 16384) length = 16384;
#ifdef SRVPKG_TLS
    if (c->secure) {
        int n;
        do { n = mbedtls_ssl_read(&c->ssl, data, length); }
        while (n == MBEDTLS_ERR_SSL_WANT_READ || n == MBEDTLS_ERR_SSL_WANT_WRITE);
        return n;
    }
#endif
    return receive_bytes(c, data, length);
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

static size_t response(struct connection *c, unsigned char *out, size_t limit) {
    char header[4097], *body;
    size_t used = 0;
    do {
        ssize_t count = receive(c, header + used, sizeof(header) - 1 - used);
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
        ssize_t count = receive(c, out + have, length - have);
        if (count <= 0) return 0;
        have += (size_t)count;
    }
    return length;
}

static size_t request(struct connection *c, const struct endpoint *ep, const char *path,
                      unsigned char *out, size_t limit) {
    char header[REPO_ORIGIN + 160];
    int n = snprintf(header, sizeof(header), "GET /%s HTTP/1.0\r\nHost: %s\r\nConnection: close\r\n\r\n",
                     path, ep->authority);
    if (n <= 0 || (size_t)n >= sizeof(header)) return 0;
    for (int sent = 0; sent < n; ) {
        const unsigned char *p = (const unsigned char *)header + sent;
        size_t left = (size_t)(n - sent);
        int count;
#ifdef SRVPKG_TLS
        if (c->secure) count = mbedtls_ssl_write(&c->ssl, p, left);
        else
#endif
            count = send_bytes(c, p, left);
        if (count <= 0) return 0;
        sent += count;
    }
    return response(c, out, limit);
}

size_t repo_get(const struct repo_documents *source, const char *path, unsigned char *out, size_t limit) {
    struct endpoint ep;
    if (!endpoint(source->origin, &ep) || ep.secure != !!source->ca) return 0;
#ifndef SRVPKG_TLS
    if (ep.secure) {
        fputs("srvpkg: HTTPS unavailable in this build.\n", stderr);
        return 0;
    }
#endif
    struct addrinfo hints = {.ai_family = AF_INET, .ai_socktype = SOCK_STREAM, .ai_protocol = IPPROTO_TCP};
    struct addrinfo *info = NULL;
    if (getaddrinfo(ep.host, ep.port, &hints, &info)) return 0;
    struct connection *c = calloc(1, sizeof(*c));
    if (!c) {
        freeaddrinfo(info);
        return 0;
    }
    size_t result = 0;
    struct timespec now;
    c->fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (c->fd >= 0 && !connect(c->fd, info->ai_addr, info->ai_addrlen) &&
        !clock_gettime(CLOCK_MONOTONIC, &now)) {
        c->deadline = now.tv_sec + 120;
#ifdef SRVPKG_TLS
        if (ep.secure) {
            c->secure = 1;
            if (handshake(c, ep.host, source->ca)) {
                result = request(c, &ep, path, out, limit);
                (void)mbedtls_ssl_close_notify(&c->ssl);
            } else fputs("srvpkg: TLS handshake or certificate verification failed.\n", stderr);
            release_tls(c);
        } else
#endif
            result = request(c, &ep, path, out, limit);
    }
    if (c->fd >= 0) close(c->fd);
    freeaddrinfo(info);
    free(c);
    return result;
}
