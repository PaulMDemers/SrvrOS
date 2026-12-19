#pragma once
#include <stdint.h>
#include <stdbool.h>

/* The Air pair's independent damage histories with a 23-bit Retina row.
 * Each 128x8 tile is one page, including the half-used rightmost tile. */
enum { B112_W=2880, B112_H=1800, B112_COLS=23, B112_ROWS=225,
       B112_PAGES=B112_COLS*B112_ROWS, B112_WORDS=B112_PAGES*1024 };
_Static_assert(B112_WORDS==2944*1800 && B112_PAGES==5175,"Retina X layout");
struct b112_tiles { uint32_t dirty[2][B112_ROWS]; };

static inline bool b112_damage(struct b112_tiles *t,unsigned x,unsigned y,unsigned w,unsigned h) {
    if (!w || !h || x>=B112_W || y>=B112_H || w>B112_W-x || h>B112_H-y) return false;
    uint32_t mask=0;
    for (unsigned c=x/128;c<=(x+w-1)/128;c++) mask|=1u<<c;
    for (unsigned r=y/8;r<=(y+h-1)/8;r++) {
        t->dirty[0][r]|=mask;
        t->dirty[1][r]|=mask;
    }
    return true;
}

#if defined(SRVROS_PRO112_APPS) || defined(SRVROS_PRO112_INTERACTIVE)
/* RAM mirror only. Read back every pair even after writing the same tile.
 * The external input can be just 32-bit aligned. No vector state or MMIO. */
typedef uint64_t b112_pair __attribute__((__may_alias__,__aligned__(4)));
static inline bool b112_audit_row(const uint32_t *dst,const uint32_t *src,unsigned width) {
    const volatile b112_pair *mirror=(const volatile b112_pair *)dst;
    const b112_pair *linear=(const b112_pair *)src;
    for (unsigned i=0;i<width/2;i+=8) {
        uint64_t diff=0;
        for (unsigned j=0;j<8;j++) diff|=mirror[i+j]^linear[i+j];
        if (diff) return false;
    }
    for (unsigned i=width/2;i<64;i++) if (mirror[i]) return false;
    return true;
}
#endif

/* The caller selects the inactive RAM image and checks its lease. */
static inline int b112_pack(struct b112_tiles *t,unsigned back,uint32_t *out,const uint32_t *in,bool audit) {
    if (back>1 || !out || !in) return -1;
    int copied=0;
    for (unsigned r=0;r<B112_ROWS;r++) {
        uint32_t mask=t->dirty[back][r];
        if (!mask && !audit) continue;
        for (unsigned c=0;c<B112_COLS;c++) {
            bool changed=mask&(1u<<c);
            if (!changed && !audit) continue;
            uint32_t *tile=out+(r*B112_COLS+c)*1024;
            unsigned w=c==B112_COLS-1 ? 64 : 128;
            for (unsigned y=0;y<8;y++) {
                const uint32_t *src=in+(r*8+y)*B112_W+c*128;
                uint32_t *dst=tile+y*128;
                if (changed) {
                    for (unsigned x=0;x<w;x++) dst[x]=src[x];
                    for (unsigned x=w;x<128;x++) dst[x]=0;
                }
#if defined(SRVROS_PRO112_APPS) || defined(SRVROS_PRO112_INTERACTIVE)
                if (audit && !b112_audit_row(dst,src,w)) return -1;
#else
                if (audit) for (unsigned x=0;x<128;x++)
                    if (((volatile uint32_t *)dst)[x]!=(x<w ? src[x] : 0)) return -1;
#endif
            }
            copied+=changed;
        }
        t->dirty[back][r]=0;
    }
    return copied;
}
