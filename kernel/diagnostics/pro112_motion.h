#pragma once
#include <stdint.h>

/* Orange bar sweeps twice across the internal panel. All horizontal
 * boundaries are 64-byte aligned, including in the last partial tile. */
enum { M112_N=300, M112_WIDTH=128, M112_STEP=32, M112_LEFT=176,
       M112_TOP=96, M112_END=1704, M112_WORDS=5175*512 };
_Static_assert(M112_LEFT+75*M112_STEP+M112_WIDTH<=2880 && M112_WORDS*2==2944*1800,
               "motion stays inside the Retina pitch");
static inline unsigned m112_x(unsigned n) {
#if defined(SRVROS_PRO112_STARTUP) && !defined(SRVROS_PRO112_IMMEDIATE)
    /* The first two surfaces must have identical pixels. */
    if (n) n--;
#endif
    unsigned p=n%150;
    return M112_LEFT+M112_STEP*(p<=75 ? p : 150-p);
}
static inline uint32_t m112_pixel(unsigned x,unsigned y,unsigned n) {
    if (x>=2880) return 0;
    if (x<16 || x>=2864 || y<16 || y>=1784) return 0xffffff;
    if (y<M112_TOP || y>=M112_END)
        return (x%160<8 && (y<56 || y>=1744)) ? 0x52d4cd : 0x12354b;
    unsigned dx=x-m112_x(n);
    if (n<M112_N && dx<M112_WIDTH)
        return dx<16 || dx>=M112_WIDTH-16 ? 0xffffff : 0xff741c;
    return 0x071629;
}
static inline unsigned m112_offset(unsigned x,unsigned y) {
    return ((y/8)*23+x/128)*512+(y%8)*64+(x%128)/2;
}
