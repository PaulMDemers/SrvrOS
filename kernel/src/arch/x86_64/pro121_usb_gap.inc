/* Automatic Pro diagnostic, CPU0. No device reads, PM reads or logging
 * in the polling loop. Copy existing samples only at service boundaries. */
enum { USB_GAP_CAP=128, USB_CHAIN_CAP=512 };
static struct {
    /* Preserve the first poll even when a service overwrites s->poll. */
    struct usb_chain_row {
        uint64_t start,end,epoch,end_epoch,tick,end_tick;
        unsigned in,bytes,flags;
    } chain[USB_CHAIN_CAP];
    struct usb_gap_row {
        uint64_t id,in,bytes,depth,call,start_us,now_us,spins;
        uint64_t poll,leave,resume,done,observed_us,epochs,waited;
        uint64_t tick_before,tick_after,poll_if,leave_if,resume_if,done_if;
    } rows[USB_GAP_CAP];
    unsigned count,started,finished,bad,start_enabled,finish_enabled;
    uint64_t max_tail;
} usb_gap;

void pro121_usb_start(struct pro121_usb_span *s,unsigned in,unsigned bytes) {
    *s=(struct pro121_usb_span){0};
    if(!jitter_enabled())return;
    s->id=++usb_gap.started;
    s->first=usb_gap.count;
    s->epoch=jitter.epoch;
    /* Unlike pro121_startup_stamp, preserve samples with either IF value. */
    s->poll_if=!jitter_masked();
    s->poll=tick_stamp();
    usb_gap.start_enabled+=s->poll_if;
    if(!s->poll || s->id>USB_CHAIN_CAP) {usb_gap.bad++;return;}
    usb_gap.chain[s->id-1]=(struct usb_chain_row){
        .start=s->poll,.epoch=s->epoch,.tick=tick_audit.count,
        .in=in,.bytes=bytes,.flags=s->poll_if};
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
    r->poll_if=s->poll_if;
    r->leave_if=!jitter_masked();
    r->leave=tick_stamp();
    if(!r->depth || r->leave<=r->poll)usb_gap.bad++;
}
void pro121_usb_resume(struct pro121_usb_span *s,unsigned waited) {
    if(!s->id || usb_gap.bad)return;
    uint64_t resume=tick_stamp();
    s->poll_if=!jitter_masked();
    struct usb_gap_row *r=&usb_gap.rows[usb_gap.count-1];
    r->resume_if=s->poll_if;
    r->resume=resume;r->tick_after=tick_audit.count;r->waited=waited;
    uint64_t call;
    if(r->id!=s->id || resume<=r->leave || pro121_usb_scope(&call)!=r->depth ||
       call!=r->call)usb_gap.bad++;
    s->epoch=jitter.epoch;
    s->poll=resume;
}
void pro121_usb_finish(struct pro121_usb_span *s,uint64_t observed_us) {
    if(!s->id)return;
    uint64_t done=tick_stamp();
    unsigned done_if=!jitter_masked();
    usb_gap.finish_enabled+=done_if;
    if(s->id>USB_CHAIN_CAP)return;
    struct usb_chain_row *c=&usb_gap.chain[s->id-1];
    c->end=done;c->end_epoch=jitter.epoch;c->end_tick=tick_audit.count;
    c->flags|=done_if<<1;
    if(done<=s->poll) {usb_gap.bad++;return;}
    if(done-s->poll>usb_gap.max_tail)usb_gap.max_tail=done-s->poll;
    for(unsigned i=s->first;i<usb_gap.count;i++) {
        struct usb_gap_row *r=&usb_gap.rows[i];
        if(r->id!=s->id || !r->resume)usb_gap.bad++;
        r->done_if=done_if;
        r->done=done;r->observed_us=observed_us;
    }
    usb_gap.finished++;
}
static void usb_gap_report(void) {
    console_printf("pro121-usb-gap: 3 %u %u %u %u %u\n",(uint64_t)usb_gap.started,
        (uint64_t)usb_gap.finished,(uint64_t)usb_gap.count,(uint64_t)usb_gap.bad,usb_gap.max_tail);
    console_printf("pro121-usb-flags: %u %u\n",
        (uint64_t)usb_gap.start_enabled,(uint64_t)usb_gap.finish_enabled);
    /* Delta encoding keeps the cumulative exit snapshot bounded. The first
     * row has absolute coordinates. No extra timestamps or hardware reads. */
    uint64_t end=0,epoch=0,tick=0;
    for(unsigned i=0;i<usb_gap.finished && i<USB_CHAIN_CAP;i++) {
        const struct usb_chain_row *c=&usb_gap.chain[i];
        console_printf("pro121-usb-chain: %u %u %u %u %u %u %u %u %u %u\n",
            (uint64_t)i+1,(uint64_t)c->in,(uint64_t)c->bytes,c->start-end,c->end-c->start,
            (uint64_t)c->flags,c->epoch-epoch,c->end_epoch-c->epoch,c->tick-tick,c->end_tick-c->tick);
        end=c->end;epoch=c->end_epoch;tick=c->end_tick;
    }
    for(unsigned i=0;i<usb_gap.count;i++) {
        const struct usb_gap_row *r=&usb_gap.rows[i];
        console_printf("pro121-usb-span: %u %u %u %u %u %u %u %u %u %u %u %u %u %u %u %u %u %u\n",
            (uint64_t)i,r->id,r->in,r->bytes,r->depth,r->call,r->start_us,r->now_us,r->spins,
            r->poll,r->leave,r->resume,r->done,r->observed_us,r->epochs,r->waited,
            r->tick_before,r->tick_after);
        console_printf("pro121-usb-if: %u %u %u %u %u\n",
            (uint64_t)i,r->poll_if,r->leave_if,r->resume_if,r->done_if);
        for(uint64_t n=r->tick_before;n<r->tick_after && n<TICK_CAP;n++)
            console_printf("pro121-usb-irq: %u %u %u\n",
                (uint64_t)i,n,(uint64_t)tick_audit.saved_if[n]);
    }
}
