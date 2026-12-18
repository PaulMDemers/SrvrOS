#ifndef SRVROS_SHA256_H
#define SRVROS_SHA256_H
#include <stddef.h>
#include <stdint.h>
struct sha256_state {
    uint32_t h[8];
    uint64_t bytes;
    uint8_t pending[64];
};
void sha256_start(struct sha256_state *);
void sha256_append(struct sha256_state *, const uint8_t *, size_t);
void sha256_finish(struct sha256_state *, uint8_t out[32]);

/* Callers bound input size and retain immutable input during calculation. */
void sha256_digest(const uint8_t *data, size_t size, uint8_t out[32]);
#endif
