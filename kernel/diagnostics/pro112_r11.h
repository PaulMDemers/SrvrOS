#pragma once
#include <stdbool.h>
#include <stdint.h>

/* Pro11,2 host validation only. No BAR pointer, PCI operations, serial
 * commands, driver or publication of board data. A future source must
 * independently verify device ownership and fencing before every load. */
enum { R11_WORDS=234, R11_BASE=0x3800, R11_CONTROL=0x23 };
enum r11_verdict {
    R11_INVALID, R11_GUARD, R11_INCOMPLETE, R11_EMPTY, R11_FORMAT,
    R11_IDENTITY, R11_CHECKSUM, R11_CHANGED, R11_VALID
};
struct r11_source {
    void *context;
    bool (*control)(void *context,uint32_t *value);
    bool (*read16)(void *context,unsigned offset,uint16_t *word);
};
struct r11_scratch { uint16_t image[2][R11_WORDS]; };
struct r11_result {
    enum r11_verdict verdict;
    unsigned guards,loads,passes;
};

/* Reflected byte update used by bcm4331_probe.c. Consume both bytes of
 * every word, including revision and stored check byte in the last word. */
static inline enum r11_verdict r11_image(const uint16_t *words,unsigned count) {
    if (!words || count!=R11_WORDS) return R11_INVALID;
    if (!words[0] || words[0]==UINT16_MAX) return R11_EMPTY;
    if (words[64]!=0x0634 || (words[233]&0xff)!=11) return R11_FORMAT;
    /* PCI product 0134 is separate from the measured shadow product. */
    if (words[2]!=0x0112 || words[3]!=0x106b || words[65]!=0x2420)
        return R11_IDENTITY;
    uint8_t crc=0xff;
    for (unsigned i=0;i<R11_WORDS;i++) {
        for (unsigned shift=0;shift<16;shift+=8) {
            crc^=(uint8_t)(words[i]>>shift);
            for (unsigned bit=0;bit<8;bit++)
                crc=(crc>>1)^((crc&1)?0xab:0);
        }
    }
    return crc==0x9f?R11_VALID:R11_CHECKSUM;
}

static inline bool r11_guard(const struct r11_source *src,struct r11_result *result) {
    uint32_t value=0;
    result->guards++;
    return src->control(src->context,&value) && value==R11_CONTROL;
}

/* Caller supplies exclusive scratch disjoint from the source. Do not
 * retry a failed load or touch the source again after a guard failure. */
static inline struct r11_result r11_validate(const struct r11_source *src,
                                             struct r11_scratch *scratch) {
    struct r11_result r={.verdict=R11_INVALID};
    if (!scratch) return r;
    if (!src || !src->control || !src->read16) goto out;
    for (unsigned pass=0;pass<2;pass++) {
        r.verdict=R11_GUARD;
        if (!r11_guard(src,&r)) goto out;
        for (unsigned i=0;i<R11_WORDS;i++) {
            if (!src->read16(src->context,R11_BASE+2*i,&scratch->image[pass][i])) {
                r.verdict=R11_INCOMPLETE;
                goto out;
            }
            r.loads++;
        }
        if (!r11_guard(src,&r)) goto out;
        r.verdict=r11_image(scratch->image[pass],R11_WORDS);
        if (r.verdict!=R11_VALID) goto out;
        r.passes++;
    }
    for (unsigned i=0;i<R11_WORDS;i++)
        if (scratch->image[0][i]!=scratch->image[1][i]) {
            r.verdict=R11_CHANGED;
            break;
        }
out:
    for (unsigned i=0;i<sizeof *scratch;i++)
        ((volatile unsigned char *)scratch)[i]=0;
    return r;
}
