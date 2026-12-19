#pragma once
#include <stdint.h>

/* The private surface is written through WB RAM, without a tiling fence.
 * X tiles are 128 BGRX pixels by eight lines. Only 64 pixels of each
 * rightmost tile row are visible. */
enum { CARD_WIDTH=2880, CARD_HEIGHT=1800, CARD_STRIDE=2944, CARD_COLS=23 };
_Static_assert(CARD_STRIDE==128*CARD_COLS && CARD_STRIDE*4==11776 &&
               CARD_STRIDE*CARD_HEIGHT*4==5175*4096,"Retina X geometry");
static inline uint32_t card_pixel112(unsigned x,unsigned y) {
    static const uint32_t bars[]={0xff414b,0xffbb30,0x32e496,0x28dbfa,0x4164ff,0xe24aff};
    static const uint8_t glyphs[][7]={
        {31,16,16,31,1,1,31}, {30,17,17,30,20,18,17}, {17,17,17,17,17,10,4},
        {30,17,17,30,20,18,17}, {14,17,17,17,17,17,14}, {31,16,16,31,1,1,31}
    };
    if (x>=CARD_WIDTH) return 0;
    if (x<16 || x>=2864 || y<16 || y>=1784) return 0xffffff;
    /* One-pixel diagonals expose tile-row and cache-line ordering errors. */
    if (x<112 || x>=2768 || y<112 || y>=1688)
        return ((x+y)%32)<3 ? 0x50e8ef : 0x124659;
    if (x>=180 && x<2700 && y>=548 && y<1052) {
        unsigned col=(x-180)/72,row=(y-548)/72;
        if (col%6<5 && (glyphs[col/6][row]&(16u>>(col%6)))) return 0xffffff;
    }
    if (x>=180 && x<2700 && y>=1180 && y<1400) return bars[(x-180)/420];
    /* A visible grid in this field is unexpected. */
    return 0x071629;
}
static inline uint64_t card_word112(unsigned i) {
    unsigned tile=i/512, x=(tile%CARD_COLS)*128+(i%64)*2;
    unsigned y=(tile/CARD_COLS)*8+(i/64)%8;
    return card_pixel112(x,y) | ((uint64_t)card_pixel112(x+1,y)<<32);
}
