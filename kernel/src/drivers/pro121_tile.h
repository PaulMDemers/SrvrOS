#ifndef PRO121_TILE_H
#define PRO121_TILE_H
#include <stdint.h>
/* X tiles are 128 32-bit pixels by 8 rows. Gen8 uses no bit-6 swap.
 * Pure index calculation, never a mapping or a scanout grant. */
static inline uint32_t pro121_tile_word(uint32_t x,uint32_t y) {
    if(x>=2560 || y>=1600)return UINT32_MAX;
    return ((y/8)*20+x/128)*1024+(y%8)*128+x%128;
}
#endif
