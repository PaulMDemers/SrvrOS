#ifndef SRVROS_DESK_WALLPAPER_DRAW_H
#define SRVROS_DESK_WALLPAPER_DRAW_H

#include <srvros/desk_render.h>

static inline uint32_t desk_wallpaper_rgb(uint32_t pixel) {
    unsigned alpha=pixel>>24;
    if(alpha==255) return pixel&0xffffff;
    unsigned r=(((pixel>>16)&255)*alpha+32*(255-alpha))/255;
    unsigned g=(((pixel>>8)&255)*alpha+42*(255-alpha))/255;
    unsigned b=((pixel&255)*alpha+52*(255-alpha))/255;
    return (r<<16)|(g<<8)|b;
}

/* Center-crop to fill the frame. Keep sampling anchored to the whole frame
 * when composing individual damage rectangles or drawing at 2x density. */
static inline void desk_wallpaper_draw(struct desk_canvas *c,struct desk_rect frame,
                                       const uint32_t *pixels,unsigned width,unsigned height) {
    if(!pixels || !width || !height || frame.w<=0 || frame.h<=0) return;
    struct desk_rect clip=desk_canvas_physical_rect(c,desk_intersect(frame,c->clip));
    if(clip.w<=0 || clip.h<=0) return;
    int scale=(int)desk_canvas_scale(c);
    unsigned w=(unsigned)(frame.w*scale),h=(unsigned)(frame.h*scale);
    unsigned crop_w=width,crop_h=height;
    if((uint64_t)width*h>(uint64_t)height*w) crop_w=(unsigned)((uint64_t)height*w/h);
    else crop_h=(unsigned)((uint64_t)width*h/w);
    if(!crop_w) crop_w=1;
    if(!crop_h) crop_h=1;
    unsigned x0=(width-crop_w)/2,y0=(height-crop_h)/2;
    uint64_t dx=((uint64_t)crop_w<<32)/w,dy=((uint64_t)crop_h<<32)/h;
    uint64_t v=(uint64_t)(clip.y-frame.y*scale)*dy;
    for(int y=clip.y;y<clip.y+clip.h;y++,v+=dy) {
        const uint32_t *row=pixels+(size_t)(y0+(v>>32))*width+x0;
        uint32_t *dest=c->pixels+(size_t)y*c->stride+clip.x;
        uint64_t u=(uint64_t)(clip.x-frame.x*scale)*dx;
        for(int x=0;x<clip.w;x++,u+=dx) dest[x]=desk_wallpaper_rgb(row[u>>32]);
    }
    c->pixel_writes+=(uint64_t)clip.w*clip.h;
}

#endif
