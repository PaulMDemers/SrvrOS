/* One disposition per rectangle, never per strip or retry. Counts describe
 * the decision before the copy, not visible tearing or unique screen area. */
enum home_reason {
    HOME_FULL,HOME_HEIGHT,HOME_AREA,HOME_BOTH,
    HOME_TRIES,HOME_EMPTY,HOME_LONG,HOME_SHORT,HOME_REASONS
};
struct home_bucket {
    uint64_t count,pixels,multi,retried,unstable,near;
    uint64_t update,w,h,need,remaining;
};
static struct {
    struct home_bucket reason[HOME_REASONS];
    uint64_t last,updates,admitted_pixels;
} home_fallback;

static void home_fallback_add(enum home_reason reason,uint64_t w,uint64_t h,
                              unsigned need,uint64_t remaining,bool unstable) {
    struct home_bucket *b=&home_fallback.reason[reason];
    if(home_fallback.last!=home_scan.updates) {
        home_fallback.last=home_scan.updates;
        home_fallback.updates++;
    }
    b->count++;
    b->pixels+=w*h;
    b->multi+=home_wait.regions>1;
    b->retried+=home_scan.retries!=0;
    b->unstable+=unstable;
    /* How often would a narrow miss explain the fallback? Observation only. */
    if(reason<HOME_TRIES)b->near+=h<=HOME_ROWS+64 && w*h<=FOURTH_PIXELS*105/100;
    else b->near+=need>remaining && need-remaining<=250;
    if(w*h>b->w*b->h) {
        b->update=home_scan.updates;
        b->w=w;b->h=h;b->need=need;b->remaining=remaining;
    }
}

static void home_size_refusal(uint64_t w,uint64_t h) {
    enum home_reason reason=w==2560 && h==1600?HOME_FULL:
        h<=HOME_ROWS?HOME_AREA:w*h<=FOURTH_PIXELS?HOME_HEIGHT:HOME_BOTH;
    home_fallback_add(reason,w,h,0,0,false);
}

static void home_timing_refusal(unsigned delay,bool unstable) {
    unsigned need=delay+HOME_REENTRY_US;
    uint64_t left=home_scan.spent>=LAUNCH_US?0:LAUNCH_US-home_scan.spent;
    enum home_reason reason=home_scan.retries>=LAUNCH_TRIES?HOME_TRIES:
        !left?HOME_EMPTY:need>LAUNCH_US?HOME_LONG:HOME_SHORT;
    home_fallback_add(reason,home_scan.w,home_scan.h,need,left,unstable);
}

static void home_fallback_report(void) {
    static const char *const label[HOME_REASONS]={
        "full","height","area","both","retries","exhausted","long","remaining"};
    console_printf("pro121-home-fallback: updates=%u admitted_pixels=%u\n",
                   home_fallback.updates,home_fallback.admitted_pixels);
    for(unsigned i=0;i<HOME_REASONS;i++) {
        const struct home_bucket *b=&home_fallback.reason[i];
        console_printf("pro121-home-reason: kind=%s count=%u pixels=%u multi=%u retried=%u unstable=%u near=%u largest_update=%u width=%u height=%u need_us=%u left_us=%u\n",
            label[i],b->count,b->pixels,b->multi,b->retried,b->unstable,b->near,
            b->update,b->w,b->h,b->need,b->remaining);
    }
}
