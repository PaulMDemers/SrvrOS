#include <assert.h>
#include <stdio.h>
#include "../userspace/deskd/input_timing.h"
/* Drive the desktop's actual movement accounting at 60 Hz. A long draw
 * and a long submission each miss one refresh. No wall clock needed. */
static void slow_frames(void) {
    static struct drag_trace trace={.extended=1};
    struct desktop_input_timing timing={0};
    uint64_t end=1000000;
    for(unsigned i=0;i<1200;i++) {
        uint64_t poll=end+100, draw=poll+100;
        uint64_t upload=draw+4000+(i==300?16667:0), submit=upload+1500;
        end+=16667+(i==300 || i==900?16667:0);
        desktop_timing_drag(&timing,end);
        desktop_trace_drag(&trace,1,1,poll,draw,upload,submit,end,0,0);
    }
    assert(timing.drag_gaps==1199 && timing.drag_late==2 && timing.drag_max==33334);
    assert(trace.ranges==1 && trace.stalls==2 && trace.range[0].moves==1200);
    const struct drag_stall *draw=&trace.stall[0],*submit=&trace.stall[1];
    assert(draw->seq==301 && draw->upload-draw->draw==20667 && draw->end-draw->submit==10967);
    assert(submit->seq==901 && submit->upload-submit->draw==4000 && submit->end-submit->submit==27634);
}
int main(void) {
    slow_frames();
    struct drag_poll_gap gap={0};
    drag_poll_loop(&gap,0,0);drag_poll_loop(&gap,3,1);
    drag_poll_wait(&gap,1,300,900);drag_poll_wait(&gap,0,910,1020);
    drag_poll_wait(&gap,1,100,1);
    assert(gap.loops==2 && gap.events==3 && gap.paints==1);
    assert(gap.gui==1 && gap.gui_us==600 && gap.sleeps==1 && gap.sleep_us==110);
    struct desktop_input_timing s={0};
    desktop_timing_poll(&s,100);desktop_timing_input(&s,100,110,1);
    desktop_timing_input(&s,100,120,1);desktop_timing_end(&s,100,200,500,1);
    assert(s.consume_to_blit.count==1 && s.consume_to_blit.max==390 && s.draw_blit.max==300);
    desktop_timing_poll(&s,10100);desktop_timing_input(&s,10100,10110,1);
    desktop_timing_end(&s,10100,10200,10500,1);
    assert(s.active_gap.count==1 && s.active_gap.max==10000);
    desktop_timing_poll(&s,20100);desktop_timing_end(&s,20100,0,0,1);
    desktop_timing_poll(&s,30200);desktop_timing_input(&s,30200,30210,1);
    desktop_timing_end(&s,30200,30300,30600,0);
    assert(s.active_gap.count==1 && s.consume_to_blit.count==2 && s.draw_blit.count==2);
    desktop_timing_poll(&s,0);desktop_timing_input(&s,0,0,1);desktop_timing_end(&s,0,0,0,1);
    assert(s.poll_gap.count==3 && s.consume_to_blit.count==2);
    desktop_timing_poll(&s,10);desktop_timing_input(&s,10,20,1);desktop_timing_end(&s,10,30,25,1);
    desktop_timing_drag(&s,1000);
    desktop_timing_drag(&s,17667);
    desktop_timing_drag(&s,0);
    desktop_timing_drag(&s,120000);
    desktop_timing_drag(&s,145000);
    desktop_timing_drag(&s,178333);
    desktop_timing_drag(&s,150000);
    assert(s.drag_gaps==3 && s.drag_late==1 && s.drag_max==33333 && s.drag_max_end==178333);
    struct drag_trace t={0};
    desktop_trace_drag(&t,1,0,0,0,0,0,0,0,0);
    desktop_trace_drag(&t,1,1,1,2,3,4,100,0,0);
    desktop_trace_drag(&t,0,1,0,0,0,0,0,0,0);
    desktop_trace_drag(&t,1,1,101,102,103,104,25100,0,0);
    desktop_trace_drag(&t,1,0,25101,25102,25103,25104,50101,0,3);
    assert(t.requests==4 && t.ranges==1 && t.stalls==1 && !t.last_move);
    assert(t.range[0].first==2 && t.range[0].last==4 && t.range[0].moves==3);
    assert(t.stall[0].seq==4 && t.stall[0].previous==25100 && t.stall[0].upload==25103 && t.stall[0].snap_to==3);
    for(unsigned i=0;i<DRAG_STALLS+3;i++) {
        desktop_trace_drag(&t,1,1,0,0,0,0,90000,0,0);
        desktop_trace_drag(&t,1,0,0,0,0,0,130000,0,0);
    }
    assert(t.ranges==DRAG_STALLS+4 && t.stalls==t.ranges && t.stall[0].seq==4);
    struct drag_trace cost={.extended=1,.wifi_flags=8};
    desktop_trace_drag(&cost,1,1,1,2,3,4,100,0,0);
    desktop_trace_drag(&cost,1,1,101,102,104,107,25100,0,0);
    cost.wifi_flags=4;
    desktop_trace_drag(&cost,1,0,25101,25102,25105,25106,50101,0,0);
    const struct drag_range *r=&cost.range[0];
    assert(r->samples==2 && r->slow==1 && r->peak_us==25001);
    assert(r->draw_us==5 && r->upload_us==4 && r->present_us==49988);
    assert(r->wifi_first==8 && r->wifi_changed);
    struct drag_trace full={.extended=1};
    desktop_trace_drag(&full,1,1,0,0,0,0,1,0,0);
    for(unsigned i=1;i<=AIR61_STALLS+1;i++)
        desktop_trace_drag(&full,1,1,0,0,0,0,1+i*30000,0,0);
    assert(full.range[0].slow==AIR61_STALLS+1 && !full.range[0].samples);
    assert(full.stalls==AIR61_STALLS+1 && full.stall[AIR61_STALLS-1].seq==AIR61_STALLS+1);
    struct srv_sched_trace q={.version=SRV_SCHED_TRACE_VERSION,.start_us=10,.end_us=90,
        .ready_us=51,.blocked_us=29,.dispatches=2,.exclusions=1};
    struct drag_wait w=drag_wait_sample(&q,9,91);
    assert(w.start==10 && w.end==90 && w.ready==51 && w.blocked==29 &&
           w.dispatches==2 && w.exclusions==1);
    assert(!drag_wait_sample(NULL,9,91).start && !drag_wait_sample(&q,11,91).start);
    assert(!drag_wait_sample(&q,9,89).start);
    q.blocked_us++;assert(!drag_wait_sample(&q,9,91).start);
    q.blocked_us=0;q.invalid=1;assert(!drag_wait_sample(&q,9,91).start);
    assert(s.draw_blit.count==2);puts("desktop timing: PASS batching, idle gaps, failed draws, invalid/backward clocks");
}
