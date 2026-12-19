#pragma once
#include <srvros/desk_log.h>
#include <srvros/gfx.h>

/* One aggregate per application process. No titles, keys or coordinates.
 * Wall times include preemption. Publish covers blit and IPC, not scanout. */
struct desk_draw_timing {
    int checked,enabled;
    unsigned count;
    uint64_t pixels,draw,submit,peak;
};
static inline long desk_draw_start(struct desk_draw_timing *t) {
    if(!t->checked) {
        struct gfx_info info={0};
        t->enabled=!gfx_info(&info) && (info.flags&GFX_FLAG_PRO112_DESKTOP);
        t->checked=1;
    }
    return t->enabled?srv_monotonic_us():-1;
}
static inline void desk_draw_finish(struct desk_draw_timing *t,const char *role,
                                    long start,long drawn,int width,int height) {
    if(start<0 || drawn<start) return;
    long end=srv_monotonic_us();
    if(end<drawn) return;
    t->pixels+=(uint64_t)width*height;
    t->draw+=drawn-start;
    t->submit+=end-drawn;
    if((uint64_t)(drawn-start)>t->peak)t->peak=drawn-start;
    t->count++;
    if(t->count==1 || !(t->count%32))
        desk_log("pro112-draw: app=%s n=%u logical_pixels=%llu draw_us=%llu submit_us=%llu peak_draw_us=%llu\n",
                 role,t->count,(unsigned long long)t->pixels,(unsigned long long)t->draw,
                 (unsigned long long)t->submit,(unsigned long long)t->peak);
}
