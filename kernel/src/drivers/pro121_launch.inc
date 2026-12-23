/* Diagnostic only. A positive reply is a delay hint before a completely
 * new blit syscall. It is only possible before the first physical write. */
enum { LAUNCH_NOW, LAUNCH_WAIT, LAUNCH_LIMIT, LAUNCH_SIZE, LAUNCH_CONTROL, LAUNCH_EXERCISE };
enum { LAUNCH_MAX=1536, LAUNCH_US=10000, LAUNCH_TRIES=8 };
struct launch_attempt {
    struct upload_stamp stamp;
    unsigned index,x,y,w,h,attempt,action,delay;
};
static struct launch_attempt attempts121[LAUNCH_MAX];
static unsigned launch_count,launch_pending;

/* At the shortest modeled line period, 156 lines cover the 1545 us
 * upload budget, 20 us of setup and one line of quantization. Reserve
 * another eight lines at each edge. Handle damage touching the top. */
static unsigned launch_delay(unsigned y,unsigned height,unsigned line) {
    unsigned open=y+height+8;
    unsigned available=(y+1646-line)%1646;
    if((line<y || line>=open) && available>=164)return 0;
    unsigned lines=(open+1646-line)%1646;
    return ((lines+1)*5440ull*1002+536999)/537000;
}

int pro121_launch_try(uint64_t pid,uint64_t x,uint64_t y,uint64_t w,uint64_t h) {
    if(!trace121.active)return 0;
    if(pid!=trace121.owner || !console_framebuffer_muted_by(pid) || trace121.failed ||
       trace121.busy || trace121.waiting || launch_count>=LAUNCH_MAX ||
       x>=2560 || y>=1600 || !w || !h || w>2560-x || h>1600-y)return pass_fail();
    if(!trace121.control && (!upload.active || upload.failed ||
       vmm_current_address_space()!=upload.a.cr3 || !upload_mode()))return pass_fail();
    struct launch_attempt *r=&attempts121[launch_count];
    const struct launch_attempt *first=r-launch_pending;
    *r=(struct launch_attempt){.index=trace121.count,.x=x,.y=y,.w=w,.h=h,.attempt=launch_pending};
    if(first->index!=r->index || first->x!=x || first->y!=y || first->w!=w || first->h!=h ||
       !pass_sample(&r->stamp) || (launch_pending && r->stamp.begin<r[-1].stamp.end))return pass_fail();
    launch_count++;
    uint64_t elapsed=r->stamp.end-first->stamp.begin;
    if(trace121.control) {
        /* Exercise unwind, yielding and resubmission on Q35, with no
         * scanline reads or timing credit. */
        r->action=launch_pending ? LAUNCH_CONTROL : LAUNCH_EXERCISE;
        if(!launch_pending)r->delay=100;
    } else if(w*h>921600 || h>800) {
        r->action=LAUNCH_SIZE;
    } else {
        bool coherent=r->stamp.frame==r->stamp.after && r->stamp.end-r->stamp.begin<=5;
        unsigned delay=coherent ? launch_delay(y,h,r->stamp.line) : 20;
        if(!delay)r->action=LAUNCH_NOW;
        else if(launch_pending==LAUNCH_TRIES || elapsed>=LAUNCH_US || delay>LAUNCH_US-elapsed)
            r->action=LAUNCH_LIMIT;
        else { r->action=LAUNCH_WAIT;r->delay=delay; }
    }
    launch_pending=r->delay ? launch_pending+1 : 0;
    return (int)r->delay;
}
