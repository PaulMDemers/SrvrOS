/* Only a negotiated Pro Home frame or the paired diagnostic may
 * interpret a positive return as a pre-write retry. The scene and damage list remain frozen through
 * desktop_present. No sleep, yield or poll in a kernel root scope. */
static inline bool pro121_scanline_desktop(bool home,const struct gfx_info *info) {
    return home && (info->flags&GFX_FLAG_SCANLINE_HINT) &&
        !(info->flags&(GFX_FLAG_FENCED_PRESENT|GFX_FLAG_MODE_SET|GFX_FLAG_PRESENT_ACTIVE|GFX_FLAG_PRO112_DESKTOP)) &&
        info->width==2560 && info->height==1600 && info->pitch==10240 && info->bpp==32;
}

struct launch_wait {
    unsigned left,yields;
    long spent;
};

static inline int launch_begin(struct launch_wait *update,unsigned count) {
    if(update->left || count>16)return -1;
    if(count && blitrect(0x44534c40+count,0,0,0,NULL,0))return -1;
    *update=(struct launch_wait){.left=count};
    return 0;
}

static int launch_rect(struct launch_wait *update,struct desk_rect p,
                       const uint32_t *pixels,unsigned stride) {
    if(!update->left)return -1;
    long begin=srv_monotonic_us(),waited=0;
    if(begin<=0)return -1;
    for(unsigned retry=0;retry<=8;retry++) {
        int delay=blitrect(p.x,p.y,p.w,p.h,pixels,stride);
        if(delay<=0) {
            if(!delay) {
                update->left--;
                update->spent+=waited;
            }
            return delay;
        }
        if(delay>10000 || retry==8)return -1;
        long start=srv_monotonic_us();
        if(start<begin+waited)return -1;
        long now=start;
        /* The kernel also bounds the sum of hints. A late yield consumes
         * all remaining wait, but the next call must still revalidate. */
        while(now-begin<10000-update->spent && now-start<delay && update->yields<3072) {
            srv_yield();
            update->yields++;
            long next=srv_monotonic_us();
            if(next<now)return -1;
            now=next;
        }
        waited=now-begin;
    }
    return -1;
}
