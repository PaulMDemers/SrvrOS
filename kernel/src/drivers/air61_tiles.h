#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Pure RAM copy for the observed no-display-swizzle Air layout.
 * Caller supplies disjoint linear source and private, inactive destination.
 * No mapping, cache publication, front selection or display access here. */
enum { AIR_WIDTH=1366, AIR_HEIGHT=768, AIR_COLS=11, AIR_ROWS=96,
       AIR_TILE_W=128, AIR_TILE_H=8, AIR_STRIDE=AIR_COLS*AIR_TILE_W,
       AIR_PIXELS=AIR_WIDTH*AIR_HEIGHT, AIR_PADDED=AIR_STRIDE*AIR_HEIGHT };
_Static_assert(AIR_PADDED*4==1056*4096 && AIR_STRIDE*4==5632,"Air X layout");
struct air61_tiles { uint16_t dirty[2][AIR_ROWS]; };

/* As in pro81_motion.inc, each back buffer accumulates damage separately.
 * Mark the full surface before the first copy and after any invalidation. */
static inline bool air61_damage(struct air61_tiles *t,unsigned x,unsigned y,unsigned w,unsigned h) {
    if (!t || !w || !h || x>=AIR_WIDTH || y>=AIR_HEIGHT || w>AIR_WIDTH-x || h>AIR_HEIGHT-y)
        return false;
    uint16_t mask=0;
    for (unsigned c=x/AIR_TILE_W;c<=(x+w-1)/AIR_TILE_W;c++) mask|=1u<<c;
    for (unsigned r=y/AIR_TILE_H;r<=(y+h-1)/AIR_TILE_H;r++) {
        t->dirty[0][r]|=mask;
        t->dirty[1][r]|=mask;
    }
    return true;
}

static inline int air61_pack(struct air61_tiles *t,unsigned back,uint32_t *dst,size_t dst_pixels,
                             const uint32_t *src,size_t src_pixels) {
    if (!t || back>1 || !dst || !src || dst_pixels<AIR_PADDED || src_pixels<AIR_PIXELS)
        return -1;
    int copied=0;
    for (unsigned r=0;r<AIR_ROWS;r++) {
        uint16_t mask=t->dirty[back][r];
        if (!mask) continue;
        for (unsigned c=0;c<AIR_COLS;c++) {
            if (!(mask&(1u<<c))) continue;
            uint32_t *tile=dst+(r*AIR_COLS+c)*1024;
            unsigned width=c==AIR_COLS-1 ? AIR_WIDTH-c*AIR_TILE_W : AIR_TILE_W;
            for (unsigned y=0;y<AIR_TILE_H;y++) {
                const uint32_t *line=src+(r*AIR_TILE_H+y)*AIR_WIDTH+c*AIR_TILE_W;
                for (unsigned x=0;x<width;x++) tile[y*AIR_TILE_W+x]=line[x];
                for (unsigned x=width;x<AIR_TILE_W;x++) tile[y*AIR_TILE_W+x]=0;
            }
            copied++;
        }
        t->dirty[back][r]=0;
    }
    return copied;
}
