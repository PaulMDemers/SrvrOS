#ifndef SRVROS_DESK_WALLPAPER_DRAW_H
#define SRVROS_DESK_WALLPAPER_DRAW_H

#include <srvros/desk_render.h>
#include <srvros/desktop_scale.h>
#include <srvros/desktop_wallpaper.h>

static inline uint32_t desk_wallpaper_rgb(uint32_t pixel) {
    unsigned alpha=pixel>>24;
    if(alpha==255) return pixel&0xffffff;
    unsigned r=(((pixel>>16)&255)*alpha+32*(255-alpha))/255;
    unsigned g=(((pixel>>8)&255)*alpha+42*(255-alpha))/255;
    unsigned b=((pixel&255)*alpha+52*(255-alpha))/255;
    return (r<<16)|(g<<8)|b;
}

static inline void desk_wallpaper_draw_tiled(struct desk_canvas *c,struct desk_rect clip,struct desk_rect frame,
    const uint32_t *pixels,unsigned width,unsigned height,uint64_t step) {
    uint64_t tile_w=(uint64_t)width<<32,tile_h=(uint64_t)height<<32;
    uint64_t start=(uint64_t)(clip.x-frame.x)*step%tile_w;
    uint64_t v=(uint64_t)(clip.y-frame.y)*step%tile_h;
    for(int y=clip.y;y<clip.y+clip.h;y++) {
        const uint32_t *row=pixels+(size_t)(v>>32)*width;
        uint32_t *dest=c->pixels+(size_t)y*c->stride+clip.x;
        uint64_t u=start;
        for(int x=0;x<clip.w;x++) {
            dest[x]=desk_wallpaper_rgb(row[u>>32]);
            u+=step;if(u>=tile_w) u-=tile_w;
        }
        v+=step;if(v>=tile_h) v-=tile_h;
    }
    c->pixel_writes+=(uint64_t)clip.w*clip.h;
}

/* Anchor sampling to the whole frame, even when composing a damage rectangle.
 * Center and Tile use the image's pixel size in the final display. Fractional
 * outputs draw to an integer backing canvas before the presentation pass. */
static inline void desk_wallpaper_draw_layout(struct desk_canvas *c,struct desk_rect frame,
    const uint32_t *pixels,unsigned width,unsigned height,enum desk_wallpaper_layout layout,unsigned output_scale) {
    if(!pixels || !width || !height || frame.w<=0 || frame.h<=0) return;
    struct desk_rect clip=desk_canvas_physical_rect(c,desk_intersect(frame,c->clip));
    if(clip.w<=0 || clip.h<=0) return;
    int scale=(int)desk_canvas_scale(c);
    struct desk_rect dest={frame.x*scale,frame.y*scale,frame.w*scale,frame.h*scale};
    unsigned quarters=scale==2 && desk_scale_fractional(output_scale)?desk_scale_quarters(output_scale):(unsigned)scale*4;
    uint64_t natural_step=((uint64_t)quarters<<32)/(scale*4);
    if(layout==DESK_WALLPAPER_TILE) {
        desk_wallpaper_draw_tiled(c,clip,dest,pixels,width,height,natural_step);
        return;
    }
    int wider=(uint64_t)width*dest.h>(uint64_t)height*dest.w;
    if(layout==DESK_WALLPAPER_FIT || layout==DESK_WALLPAPER_CENTER) {
        int w=dest.w,h=dest.h;
        if(layout==DESK_WALLPAPER_CENTER) {
            w=(int)(((uint64_t)width*scale*4+quarters-1)/quarters);
            h=(int)(((uint64_t)height*scale*4+quarters-1)/quarters);
        } else if(wider) h=(int)((uint64_t)height*w/width);
        else w=(int)((uint64_t)width*h/height);
        if(!w) w=1;
        if(!h) h=1;
        dest.x+=(dest.w-w)/2;dest.y+=(dest.h-h)/2;dest.w=w;dest.h=h;
        clip=desk_intersect(clip,dest);
        if(!clip.w || !clip.h) return;
    }
    uint64_t source_w=(uint64_t)width<<32,source_h=(uint64_t)height<<32;
    uint64_t dx=source_w/dest.w,dy=source_h/dest.h,x0=0,y0=0;
    if(layout==DESK_WALLPAPER_FILL) {
        /* Use one scale for both axes. Keep a fractional crop when the
         * display aspect ratio cuts through a source pixel. */
        if(wider) { dx=dy;x0=(source_w-dx*dest.w)/2; }
        else { dy=dx;y0=(source_h-dy*dest.h)/2; }
    }
    if(layout==DESK_WALLPAPER_CENTER) dx=dy=natural_step;
    else { x0+=dx/2;y0+=dy/2; }
    uint64_t v=y0+(uint64_t)(clip.y-dest.y)*dy;
    for(int y=clip.y;y<clip.y+clip.h;y++,v+=dy) {
        const uint32_t *row=pixels+(size_t)(v>>32)*width;
        uint32_t *out=c->pixels+(size_t)y*c->stride+clip.x;
        uint64_t u=x0+(uint64_t)(clip.x-dest.x)*dx;
        for(int x=0;x<clip.w;x++,u+=dx) out[x]=desk_wallpaper_rgb(row[u>>32]);
    }
    c->pixel_writes+=(uint64_t)clip.w*clip.h;
}

static inline void desk_wallpaper_draw(struct desk_canvas *c,struct desk_rect frame,
    const uint32_t *pixels,unsigned width,unsigned height) {
    desk_wallpaper_draw_layout(c,frame,pixels,width,height,DESK_WALLPAPER_FILL,0);
}

#endif
