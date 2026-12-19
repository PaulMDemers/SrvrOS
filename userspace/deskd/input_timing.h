#ifndef DESKD_INPUT_TIMING_H
#define DESKD_INPUT_TIMING_H
#include <srvros/perf_sample.h>
#include <srvros/scheduler_abi.h>
/* Software intervals only: no device arrival timestamp or display scanout. */
struct desktop_input_timing {
    struct perf_sample poll_gap,active_gap,consume_to_blit,draw_blit;
    uint64_t last_poll,first_input;
    uint64_t drag_end,drag_gaps,drag_late,drag_max,drag_max_end;
    unsigned previous_motion,motion,events;
};
/* Compare successive completed drag frames only. Keep the worst absolute
 * time so it can be compared to storage and scheduler intervals. The 25 ms
 * threshold flags a long software gap, not a hardware frame count. */
static inline void desktop_timing_drag(struct desktop_input_timing *s,uint64_t end) {
    if (s->drag_end && end>s->drag_end) {
        uint64_t gap=end-s->drag_end;
        ++s->drag_gaps;
        if (gap>25000) ++s->drag_late;
        if (gap>s->drag_max) {s->drag_max=gap;s->drag_max_end=end;}
    }
    s->drag_end=end;
}
/* Retain only ranges and exceptions. A poll without a paint breaks the
 * original adjacent-loop metric, but must not hide a missed refresh while
 * the button remains down. Sequence numbers count fenced requests only. */
enum { DRAG_RANGES=32, DRAG_STALLS=64, AIR61_STALLS=256 };
struct drag_range {
    uint64_t first,last,moves,first_us,last_us;
    uint64_t slow,peak_us,samples,draw_us,upload_us,present_us;
    unsigned wifi_first,wifi_changed;
};
struct drag_stall { uint64_t seq,previous,poll,draw,upload,submit,end; unsigned snap_from,snap_to; };
struct drag_wait {
    uint64_t start,end,ready,blocked,dispatches,exclusions;
};
/* A zero start marks a missing or invalid measurement. No nested trace
 * is opened when the full render tracer owns this thread. */
static inline struct drag_wait drag_wait_sample(const struct srv_sched_trace *q,
                                               uint64_t submit,uint64_t end) {
    if(!q || !submit || q->version!=SRV_SCHED_TRACE_VERSION || q->invalid ||
       q->start_us<submit || q->end_us<q->start_us || q->end_us>end ||
       q->ready_us>q->end_us-q->start_us ||
       q->blocked_us>q->end_us-q->start_us-q->ready_us)return (struct drag_wait){0};
    return (struct drag_wait){q->start_us,q->end_us,q->ready_us,q->blocked_us,
                              q->dispatches,q->exclusions};
}
/* Completed loops between movement frames only. The current mouse
 * scan belongs to the new frame. Wait times include redispatch. */
struct drag_poll_gap {
    unsigned loops,events,paints,gui,sleeps;
    uint64_t gui_us,sleep_us;
};
static inline void drag_poll_loop(struct drag_poll_gap *g,unsigned events,int painted) {
    g->loops++;
    g->events+=events;
    g->paints+=!!painted;
}
static inline void drag_poll_wait(struct drag_poll_gap *g,int gui,long begin,long end) {
    if(begin<=0 || end<begin)return;
    if(gui) { g->gui++; g->gui_us+=end-begin; }
    else { g->sleeps++; g->sleep_us+=end-begin; }
}
struct drag_trace {
    uint64_t requests,ranges,stalls,last_move;
    struct drag_range range[DRAG_RANGES];
    unsigned extended,wifi_flags;
    struct drag_stall stall[AIR61_STALLS];
};
static inline void desktop_trace_drag(struct drag_trace *t,int presented,int held,
        uint64_t poll,uint64_t draw,uint64_t upload,uint64_t submit,uint64_t end,
        unsigned snap_from,unsigned snap_to) {
    if (presented) ++t->requests;
    if (presented && end) {
        if (!t->last_move) ++t->ranges;
        if (t->ranges<=DRAG_RANGES) {
            struct drag_range *r=&t->range[t->ranges-1];
            if (!t->last_move) { r->first=t->requests; r->first_us=end; }
            r->last=t->requests; r->last_us=end;
            /* Keep totals even after the detailed stall buffer fills.
             * The first frame has no preceding interval within this drag. */
            if(t->extended) {
                if(!r->moves)r->wifi_first=t->wifi_flags;
                if(r->wifi_first!=t->wifi_flags)r->wifi_changed=1;
                if(t->last_move && end>t->last_move) {
                    uint64_t gap=end-t->last_move;
                    r->slow+=gap>25000;
                    if(gap>r->peak_us)r->peak_us=gap;
                    if(draw>=t->last_move && draw<=upload && upload<=submit && submit<=end) {
                        r->samples++;
                        r->draw_us+=upload-draw;
                        r->upload_us+=submit-upload;
                        r->present_us+=end-submit;
                    }
                }
            }
            ++r->moves;
        }
        if (t->last_move && (end<=t->last_move || end-t->last_move>25000)) {
            uint64_t i=t->stalls++;
            if (i<(t->extended?AIR61_STALLS:DRAG_STALLS))
                t->stall[i]=(struct drag_stall){t->requests,t->last_move,poll,draw,upload,submit,end,snap_from,snap_to};
        }
        t->last_move=end;
    }
    if (!held) t->last_move=0;
}
static inline void desktop_timing_poll(struct desktop_input_timing *s,uint64_t now) {
    if(now && s->last_poll && now>=s->last_poll) perf_record(&s->poll_gap,now-s->last_poll);
    s->previous_motion=s->motion;s->motion=0;s->events=0;s->first_input=0;
    /* Active cadence is recorded on the first motion below. */
}
static inline void desktop_timing_input(struct desktop_input_timing *s,uint64_t poll,uint64_t now,int motion) {
    if(!s->events++) s->first_input=now;
    if(motion && !s->motion && s->previous_motion && poll && s->last_poll && poll>=s->last_poll)
        perf_record(&s->active_gap,poll-s->last_poll);
    if(motion) s->motion=1;
}
static inline void desktop_timing_end(struct desktop_input_timing *s,uint64_t poll,uint64_t start,uint64_t end,int success) {
    if(success && start && end>=start) {
        perf_record(&s->draw_blit,end-start);
        if(s->events && s->first_input && end>=s->first_input)
            perf_record(&s->consume_to_blit,end-s->first_input);
    }
    s->last_poll=poll;
}
#endif
