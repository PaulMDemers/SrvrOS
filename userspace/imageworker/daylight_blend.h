#ifndef DESK_DAYLIGHT_BLEND_H
#define DESK_DAYLIGHT_BLEND_H
#include <math.h>
#include <srvros/wallpaper_daylight.h>

static double daylight_linearize(double value) {
    return value<=0.04045?value/12.92:pow((value+0.055)/1.055,2.4);
}

/* Convert sRGB samples to 16-bit linear light, interpolate there, and
 * convert back. The transfer curves are independent of the current phase. */
static void daylight_blend(uint32_t *out,const uint32_t *a,const uint32_t *b,size_t count,unsigned weight) {
    static uint16_t linear[256];
    static uint8_t srgb[65536];
    if(!linear[255]) {
        unsigned start=0;
        for(unsigned i=0;i<256;i++) {
            linear[i]=(uint16_t)(daylight_linearize(i/255.0)*65535+0.5);
            unsigned end=i==255?65536:(unsigned)ceil(daylight_linearize((i+0.5)/255.0)*65535);
            for(;start<end;start++) srgb[start]=(uint8_t)i;
        }
    }
    uint32_t left[256],right[256];
    for(unsigned i=0;i<256;i++) {
        left[i]=linear[i]*(DESK_DAYLIGHT_WEIGHT-weight)+DESK_DAYLIGHT_WEIGHT/2;
        right[i]=linear[i]*weight;
    }
    for(size_t i=0;i<count;i++) {
        uint32_t x=a[i],y=b[i];
        unsigned red=srgb[(left[(x>>16)&255]+right[(y>>16)&255])/DESK_DAYLIGHT_WEIGHT];
        unsigned green=srgb[(left[(x>>8)&255]+right[(y>>8)&255])/DESK_DAYLIGHT_WEIGHT];
        unsigned blue=srgb[(left[x&255]+right[y&255])/DESK_DAYLIGHT_WEIGHT];
        out[i]=0xff000000u | (red<<16) | (green<<8) | blue;
    }
}
#endif
