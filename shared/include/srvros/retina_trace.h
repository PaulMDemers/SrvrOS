#pragma once
#include <stdint.h>

/* Three printable digits per 18-bit field. Reserve all ones for overflow
 * (including a backwards clock). No formatting on the presentation path. */
static inline char *retina_field(char *out,uint64_t v) {
    static const char digits[]="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    if (v>=262143) v=262143;
    *out++=digits[v>>12];
    *out++=digits[(v>>6)&63];
    *out++=digits[v&63];
    return out;
}
