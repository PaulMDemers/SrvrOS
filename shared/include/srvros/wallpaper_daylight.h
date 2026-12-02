#ifndef SRVROS_WALLPAPER_DAYLIGHT_H
#define SRVROS_WALLPAPER_DAYLIGHT_H
#include <srvros/desktop_wallpaper.h>
#include <srvros/wallpaper_daylight_data.h>

enum { DESK_DAYLIGHT_STEP_MINUTES=5, DESK_DAYLIGHT_WEIGHT=256 };
struct desk_daylight_mix { uint16_t style,first,second,weight; };

static inline int desk_daylight_style_valid(unsigned style) {
    return style && style<=DESK_WALLPAPER_GENERATED_COUNT;
}
static inline int desk_daylight_mix_valid(const struct desk_daylight_mix *mix) {
    return desk_daylight_style_valid(mix->style) && mix->first<DESK_DAYLIGHT_FRAME_COUNT &&
        mix->second<DESK_DAYLIGHT_FRAME_COUNT && mix->weight<DESK_DAYLIGHT_WEIGHT &&
        ((!mix->weight && mix->first==mix->second) || (mix->weight && mix->first!=mix->second));
}

/* Follow the same fixed UTC offset as the desktop clock. A zero style
 * represents an unavailable clock. Repeated anchors collapse to one frame. */
static inline struct desk_daylight_mix desk_daylight_at(unsigned style,int64_t utc_us,int offset_minutes) {
    if(!desk_daylight_style_valid(style) || utc_us<0) return (struct desk_daylight_mix){0};
    int64_t local=utc_us/60000000+offset_minutes;
    unsigned minute=(unsigned)((local%1440+1440)%1440);
    minute-=minute%DESK_DAYLIGHT_STEP_MINUTES;
    const struct desk_daylight_anchor *a=desk_daylight_anchors;
    while(minute>=a[1].minute) a++;
    unsigned weight=(minute-a[0].minute)*DESK_DAYLIGHT_WEIGHT/(a[1].minute-a[0].minute);
    if(a[0].frame==a[1].frame) weight=0;
    return (struct desk_daylight_mix){style,a[0].frame,weight?a[1].frame:a[0].frame,weight};
}

static inline int desk_daylight_path(char *path,size_t capacity,unsigned style,unsigned frame) {
    if(!desk_daylight_style_valid(style) || frame>=DESK_DAYLIGHT_FRAME_COUNT) return -1;
    int n=snprintf(path,capacity,DESK_WALLPAPER_SYSTEM "/daylight/%u-%u.png",style,frame);
    return n<0 || (size_t)n>=capacity?-1:0;
}
#endif
