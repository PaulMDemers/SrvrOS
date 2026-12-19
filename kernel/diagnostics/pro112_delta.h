#pragma once
#include "pro112_broker_tiles.h"

/* Single synchronous publisher. Each bit denotes a complete 64-byte line
 * in the inactive X tile. Only read masks for tiles in the output bitmap. */
struct b112_delta {
    uint64_t lines[B112_PAGES];
    unsigned candidates,writes;
};
extern struct b112_delta delta112;

static inline bool b112_equal_line(const uint32_t *a,const uint32_t *b) {
    for (unsigned i=0;i<16;i+=2) {
        uint64_t x,y;
        __builtin_memcpy(&x,a+i,sizeof(x));
        __builtin_memcpy(&y,b+i,sizeof(y));
        if (x!=y) return false;
    }
    return true;
}

/* Both slots must already be initialized, including the zero edge padding.
 * The other slot keeps accumulating its own damage until its turn. */
static inline int b112_delta_pack(struct b112_tiles *t,unsigned back,uint32_t *out,
    const uint32_t *in,bool audit,uint32_t *dirty,struct b112_delta *d) {
    if (back>1 || !out || !in || !dirty || !d) return -1;
    d->candidates=d->writes=0;
    int copied=0;
    for (unsigned r=0;r<B112_ROWS;r++) {
        uint32_t pending=t->dirty[back][r];
        dirty[r]=0;
        while (pending) {
            unsigned c=__builtin_ctz(pending),tile=r*B112_COLS+c;
            pending&=pending-1;
            d->candidates++;
            uint64_t mask=0;
            unsigned width=c==B112_COLS-1 ? 64 : 128;
            for (unsigned y=0;y<8;y++) {
                const uint32_t *src=in+(r*8+y)*B112_W+c*128;
                uint32_t *dst=out+tile*1024+y*128;
                for (unsigned x=0;x<width;x+=16) {
                    if (b112_equal_line(dst+x,src+x)) continue;
                    __builtin_memcpy(dst+x,src+x,64);
                    mask|=UINT64_C(1)<<(8*y+x/16);
                    d->writes++;
                }
            }
            d->lines[tile]=mask;
            if (mask) { dirty[r]|=1u<<c; copied++; }
        }
        t->dirty[back][r]=0;
    }
    /* With pending bits consumed the reference packer only verifies. */
    if (audit && b112_pack(t,back,out,in,true)!=0) return -1;
    return copied;
}
