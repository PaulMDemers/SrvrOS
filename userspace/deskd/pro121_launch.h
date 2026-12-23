/* Only the paired wide diagnostic binary interprets a positive return
 * as a pre-write retry. The scene and damage list remain frozen through
 * desktop_present. No sleep, yield or poll in a kernel root scope. */
static int launch_rect(struct desk_rect p,const uint32_t *pixels,unsigned stride) {
    long begin=srv_monotonic_us();
    unsigned yields=0;
    for(unsigned retry=0;retry<=8;retry++) {
        int delay=blitrect(p.x,p.y,p.w,p.h,pixels,stride);
        if(delay<=0)return delay;
        if(delay>10000 || retry==8)return -1;
        long start=srv_monotonic_us();
        if(begin<=0 || start<begin)return -1;
        long now=start;
        while(now-begin<10000 && now-start<delay && yields<3072) {
            srv_yield();
            yields++;
            long next=srv_monotonic_us();
            if(next<now)return -1;
            now=next;
        }
    }
    return -1;
}
