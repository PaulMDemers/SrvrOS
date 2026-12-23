/* Pro comparison only. Both phases go through desktop_present. The
 * automatic phase supplies coordinates, never artificial input events. */
static struct {
    bool configured,opened,closed;
    unsigned moves,manual;
    long next;
    int x,y;
    const char *prompt;
} wide;

#ifdef SRVROS_PRO121_LAUNCH
/* Save input-batch boundaries in RAM. No console I/O during movement.
 * A retry does not increment uploaded_rects. A press or release can
 * legitimately produce no damage. */
enum { DRAG_PRESS=1, DRAG_MOVE=2, DRAG_RELEASE=4, DRAG_CANCEL=8, DRAG_MAX=1536 };
struct drag_batch {
    struct desk_rect old,now;
    uint64_t poll,release,ordered;
    unsigned first,count,events,flags;
};
static struct drag_batch drag_batches[DRAG_MAX];
static unsigned drag_recorded,drag_dropped;
static void drag_record(struct drag_batch batch) {
    if(drag_recorded<DRAG_MAX)drag_batches[drag_recorded++]=batch;
    else drag_dropped++;
}
static void drag_report(void) {
    desk_log("pro121-turn-end: %u %u %u\n",drag_recorded,drag_dropped,uploaded_rects);
    for(unsigned i=0;i<drag_recorded;i++) {
        const struct drag_batch *b=&drag_batches[i];
        desk_log("pro121-turn: %u %llu %u %u %u %u %d %d %d %d %d %d %llu %llu\n",
            i,(unsigned long long)b->poll,b->first,b->count,b->events,b->flags,
            b->old.x,b->old.y,b->now.x,b->now.y,b->now.w,b->now.h,
            (unsigned long long)b->release,(unsigned long long)b->ordered);
    }
}
/* Only the strip sample ends at move 16. Continue measuring every drag
 * from pointer poll through composition and the final write fence. */
static struct {
    unsigned moves,events,releases;
    uint64_t first,last,released,dispatch,compose,upload,total,peak;
} sustained;
static bool release_cue;
static bool sustained_move(uint64_t poll,uint64_t begin,uint64_t upload,unsigned events) {
    __asm__ volatile("mfence" ::: "memory");
    uint64_t end=(uint64_t)srv_monotonic_us();
    if(!events || !poll || poll>begin || begin>upload || upload>end ||
       poll<sustained.last)return false;
    if(!sustained.moves)sustained.first=poll;
    sustained.moves++;
    sustained.events+=events;
    sustained.last=end;
    sustained.dispatch+=begin-poll;
    sustained.compose+=upload-begin;
    sustained.upload+=end-upload;
    sustained.total+=end-poll;
    if(end-poll>sustained.peak)sustained.peak=end-poll;
    return true;
}
static void sustained_report(void) {
    desk_log("pro121-drag-total: %u %u %u %llu %llu %llu\n",
        sustained.moves,sustained.events,sustained.releases,
        (unsigned long long)sustained.first,(unsigned long long)sustained.last,
        (unsigned long long)sustained.released);
    desk_log("pro121-drag-us: %llu %llu %llu %llu %llu\n",
        (unsigned long long)sustained.dispatch,(unsigned long long)sustained.compose,
        (unsigned long long)sustained.upload,(unsigned long long)sustained.total,
        (unsigned long long)sustained.peak);
}
#endif

static void wide_notice(struct session *s,const char *msg) {
    s->scene.automatic_test=1;
    snprintf(s->scene.notice,sizeof s->scene.notice,"%s",msg);
    desk_damage_add(&s->damage,(struct desk_rect){0,688,1280,36});
}

static int wide_step(struct session *s,uint64_t ready,bool idle,bool dragged) {
    if(wide.prompt) {
        wide_notice(s,wide.prompt);
        wide.prompt=NULL;
    }
    long now=srv_monotonic_us();
#ifdef SRVROS_PRO121_LAUNCH
    if(wide.closed && !release_cue && now>0 && (uint64_t)now>=ready+12000000) {
        release_cue=true;
        wide_notice(s,"Release Help now. Wait for Ubuntu.");
    }
#endif
    if(!ready || now<=0 || (uint64_t)now<ready+1000000 || wide.closed)return 0;
    struct desktop_window *w=desktop_window_at(&s->scene,0);
    if(!w || w->application!=DESK_APP_HELP || !w->pixels || !session_client(s,0)->pid)return -1;
    if(wide.moves==96) {
        if((uint64_t)now>=ready+13000000) {
            if(blitrect(0x44534c34,0,0,0,NULL,0))return -1;
            wide.closed=true;
            wide_notice(s,"Release Help now. Wait for Ubuntu.");
            return 0;
        }
        return dragged && (w->frame.x!=wide.x || w->frame.y!=wide.y) ? 2 : 0;
    }
    if(!idle || s->damage.count || session_client(s,0)->awaiting || now<wide.next)return 0;
    if(!wide.configured) {
        if(!resize_apply(s,0,(struct desk_rect){128,160,506,376}))return -1;
        wide_notice(s,"Watch Help move automatically. Wait for the drag prompt.");
        wide.configured=true;
        wide.next=now+500000;
        wide.x=128;wide.y=160;
        return 0;
    }
    if(w->frame.x!=wide.x || w->frame.y!=wide.y || w->frame.w!=506 || w->frame.h!=376 ||
       w->maximized || w->minimized)return -1;
    if(!wide.opened) {
        if(blitrect(0x44534c32,0,0,0,NULL,0))return -1;
        wide.opened=true;
#ifdef SRVROS_PRO121_LAUNCH
        desk_log("pro121-launch-desktop: wait_us=10000 retries=8 tiers=4 fourth_rows=1056 fourth_pixels=1850000 fourth_us=3000 shared=1\n");
#endif
    }
    damage_window(s,0);
#ifdef SRVROS_PRO121_LAUNCH
    /* At 2x scale these produce 1152x768, 1212x782, 1184x804
     * and 1224x908 damage. Every six moves return to the stop band. */
    static const int step[][2]={{64,0},{94,7},{80,18},{100,70}};
    unsigned group=wide.moves/24;
    int dx=step[group][0]*((wide.moves/6)%2 ? -1 : 1);
    int dy=step[group][1]*(wide.moves%6<3 ? 1 : -1);
    /* Return to (128,160) after each pair. Cover tier three, then
     * 1766 x 1030 and the observed 1676 x 1042 fourth-tier union. */
    if(wide.moves>=84)dx=(wide.moves%2 ? -100 : 100);
    if(wide.moves>=90) {
        static const int jumps[][2]={{303,106},{371,131},{326,137}};
        unsigned pair=(wide.moves-90)/2;
        int sign=wide.moves%2 ? -1 : 1;
        dx=sign*jumps[pair][0];
        dy=sign*jumps[pair][1];
    }
    wide.next=now+(group ? 10000 : 20000);
#else
    int dx=(wide.moves/6)%2 ? -64 : 64,dy=0;
    wide.next=now+(wide.moves<48?40000:20000);
#endif
    if(!desktop_window_drag(1280,800,w->frame,wide.x+dx,wide.y+dy,&w->frame))return -1;
    damage_window(s,0);
    return 1;
}

static bool wide_order(struct session *s,int phase,long begin,unsigned events) {
    __asm__ volatile("mfence" ::: "memory");
    long end=srv_monotonic_us();
    struct desk_rect r=desktop_window_at(&s->scene,0)->frame;
    unsigned n=phase==1 ? ++wide.moves : ++wide.manual;
    if(phase==1 && n%6==0) {
        if(r.y!=160)return false;
        for(unsigned poll=0;;poll++) {
            int state=blitrect(0x44534c33,0,0,0,NULL,0);
            if(state==0)break;
            if(state!=1 || poll>=8191 || srv_monotonic_us()-end>45000)return false;
            srv_yield();
        }
    }
    desk_log("pro121-wide: %d %u %d %d %d %d %ld %ld %u\n",
             phase,n,wide.x,wide.y,r.x,r.y,begin,end,events);
    wide.x=r.x;wide.y=r.y;
    if(phase==1 && n==96) {
#ifdef SRVROS_PRO121_LAUNCH
        wide.prompt="Drag Help far and fast by its title bar. Reverse diagonally, release and repeat.";
#else
        wide.prompt="Drag Help left and right by its title bar now. Wait for automatic return.";
#endif
        desk_log("pro121-wide-manual: x=128 y=160 width=506\n");
    }
    if(phase==2 && n==16) {
        if(blitrect(0x44534c34,0,0,0,NULL,0))return false;
        wide.closed=true;
#ifndef SRVROS_PRO121_LAUNCH
        wide.prompt="Measurement finished. Release Help and wait for Ubuntu.";
#endif
    }
    return true;
}
