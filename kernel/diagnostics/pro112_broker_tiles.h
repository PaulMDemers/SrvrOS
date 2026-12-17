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
                if (audit) for (unsigned x=0;x<128;x++)
                    if (((volatile uint32_t *)dst)[x]!=(x<w ? src[x] : 0)) return -1;
            }
            copied+=changed;
        }
        t->dirty[back][r]=0;
    }
    return copied;
}
