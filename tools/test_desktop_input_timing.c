#include <assert.h>
#include <stdio.h>
#include "../userspace/deskd/input_timing.h"
int main(void) {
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
    assert(s.draw_blit.count==2);puts("desktop timing: PASS batching, idle gaps, failed draws, invalid/backward clocks");
}
