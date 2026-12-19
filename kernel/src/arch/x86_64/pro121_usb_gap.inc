/* Automatic Pro diagnostic, CPU0. No device reads, PM reads or logging
 * in the polling loop. Copy existing samples only at service boundaries. */
enum { USB_GAP_CAP=128 };
static struct {
    struct usb_gap_row {
        uint64_t id,in,bytes,depth,call,start_us,now_us,spins;
        uint64_t poll,leave,resume,done,observed_us,epochs,waited;
        uint64_t tick_before,tick_after;
    } rows[USB_GAP_CAP];
    unsigned count,started,finished,bad;
    uint64_t max_tail;
} usb_gap;

void pro121_usb_start(struct pro121_usb_span *s) {
    *s=(struct pro121_usb_span){0};
    if(!jitter_enabled())return;
    s->id=++usb_gap.started;
    s->first=usb_gap.count;
    s->epoch=jitter.epoch;
    s->poll=pro121_startup_stamp();
    if(!s->poll)usb_gap.bad++;
}
void pro121_usb_leave(struct pro121_usb_span *s,unsigned in,unsigned bytes,
                      uint64_t start,uint64_t now,uint64_t spins) {
    if(!s->id)return;
    if(usb_gap.count==USB_GAP_CAP) {usb_gap.bad++;return;}
    struct usb_gap_row *r=&usb_gap.rows[usb_gap.count++];
    r->id=s->id;r->in=in;r->bytes=bytes;r->start_us=start;r->now_us=now;r->spins=spins;
    r->depth=pro121_usb_scope(&r->call);
    r->poll=s->poll;r->epochs=jitter.epoch-s->epoch;
    r->tick_before=tick_audit.count;
    r->leave=pro121_startup_stamp();
    if(!r->depth || r->leave<=r->poll)usb_gap.bad++;
}
void pro121_usb_resume(struct pro121_usb_span *s,unsigned waited) {
    if(!s->id || usb_gap.bad)return;
    uint64_t resume=pro121_startup_stamp();
    struct usb_gap_row *r=&usb_gap.rows[usb_gap.count-1];
    r->resume=resume;r->tick_after=tick_audit.count;r->waited=waited;
    uint64_t call;
    if(r->id!=s->id || resume<=r->leave || pro121_usb_scope(&call)!=r->depth ||
       call!=r->call)usb_gap.bad++;
    s->epoch=jitter.epoch;
    s->poll=resume;
}
void pro121_usb_finish(struct pro121_usb_span *s,uint64_t observed_us) {
    if(!s->id)return;
    uint64_t done=pro121_startup_stamp();
    if(done<=s->poll) {usb_gap.bad++;return;}
    if(done-s->poll>usb_gap.max_tail)usb_gap.max_tail=done-s->poll;
    for(unsigned i=s->first;i<usb_gap.count;i++) {
        struct usb_gap_row *r=&usb_gap.rows[i];
        if(r->id!=s->id || !r->resume)usb_gap.bad++;
        r->done=done;r->observed_us=observed_us;
    }
    usb_gap.finished++;
}
static void usb_gap_report(void) {
    console_printf("pro121-usb-gap: 1 %u %u %u %u %u\n",(uint64_t)usb_gap.started,
        (uint64_t)usb_gap.finished,(uint64_t)usb_gap.count,(uint64_t)usb_gap.bad,usb_gap.max_tail);
    for(unsigned i=0;i<usb_gap.count;i++) {
        const struct usb_gap_row *r=&usb_gap.rows[i];
        console_printf("pro121-usb-span: %u %u %u %u %u %u %u %u %u %u %u %u %u %u %u %u %u %u\n",
            (uint64_t)i,r->id,r->in,r->bytes,r->depth,r->call,r->start_us,r->now_us,r->spins,
            r->poll,r->leave,r->resume,r->done,r->observed_us,r->epochs,r->waited,
            r->tick_before,r->tick_after);
    }
}
