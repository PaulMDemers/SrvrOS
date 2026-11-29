#include <assert.h>
#include <stdio.h>
#include "../userspace/deskd/presentation.h"
#include "../userspace/deskd/haswell_present.h"

struct fixture { unsigned events[8],count;struct desk_rect seen[8];int fail; };
static void compose(void *context,struct desk_rect rect) {
    struct fixture *f=context;f->events[f->count]=1;f->seen[f->count++]=rect;
}
static int upload(void *context,struct desk_rect rect) {
    struct fixture *f=context;f->events[f->count]=2;f->seen[f->count++]=rect;return f->fail;
}
int main(void) {
    const struct desktop_present_ops ops={compose,upload};
    struct desk_damage damage={.width=4,.height=3,.count=2,
        .rects={{0,0,2,2},{3,2,1,1}}};
    struct fixture f={0};uint64_t bytes=7;
    assert(!desktop_present(&damage,2,7,5,&ops,&f,&bytes));
    assert(f.count==4 && f.events[0]==1 && f.events[1]==1 && f.events[2]==2 && f.events[3]==2);
    assert(f.seen[0].x==0 && f.seen[1].x==3 && f.seen[2].x==0 && f.seen[3].x==3);
    assert(bytes==7+4*4*4+1*1*4);
    f=(struct fixture){.fail=1};bytes=0;
    assert(desktop_present(&damage,1,4,3,&ops,&f,&bytes));
    assert(f.count==4 && f.events[0]==1 && f.events[1]==1 && f.events[2]==2 && f.events[3]==2);
    assert(bytes==20);
    damage.count=0;f=(struct fixture){0};bytes=9;
    assert(!desktop_present(&damage,1,4,3,&ops,&f,&bytes) && !f.count && bytes==9);
    uint32_t raster[100], whole[16], partial[16];
    struct desk_canvas canvas={.pixels=raster,.width=4,.height=4,.stride=10,.scale=2};
    for(unsigned y=0;y<8;y++)for(unsigned x=0;x<10;x++)raster[y*10+x]=(x*24+y*8)*0x010101u;
    const unsigned scales[]={DESK_SCALE_125,DESK_SCALE_150,DESK_SCALE_175};
    for(unsigned i=0;i<3;i++) {
        unsigned scale=scales[i];
        desktop_fractional_band(&canvas,(struct desk_rect){0,0,4,4},scale,whole);
        for(int y=0;y<4;y++)desktop_fractional_band(&canvas,(struct desk_rect){0,y,4,1},scale,partial+y*4);
        for(unsigned p=0;p<16;p++)assert(whole[p]==partial[p]);
        struct desk_rect edge=desktop_output_rect((struct desk_rect){1,1,1,1},scale,4,4);
        assert(edge.x==1 && edge.y==1 && edge.w==(i==2?3:2) && edge.h==edge.w);
    }
    desktop_fractional_band(&canvas,(struct desk_rect){0,0,1,1},DESK_SCALE_125,whole);
    assert(whole[0]==0x0c0c0c);
    puts("desktop-presentation: PASS compose-before-upload, clipped scaled byte accounting, failed uploads and empty frame");
    puts("desktop-presentation: PASS fractional damage edges, weighted samples, and tile-invariant output");

    struct hsw_present_queue queue = {0};
    uint16_t spans[HSW_PRESENT_BATCH];
    hsw_present_damage(&queue, (struct desk_rect){255, 0, 2, 1});
    hsw_present_damage(&queue, (struct desk_rect){1365, 0, 1, 1});
    hsw_present_damage(&queue, (struct desk_rect){255, 0, 2, 1});
    assert(queue.pending == 3 && hsw_present_select(&queue, spans) == 3);
    assert(spans[0] == 0 && spans[1] == 1 && spans[2] == 5);
    assert(hsw_present_commit(&queue, spans, 1) == 1024);
    hsw_present_damage(&queue, (struct desk_rect){0, 0, 1, 1});
    assert(hsw_present_select(&queue, spans) == 3 && spans[0] == 1 && spans[1] == 5 && spans[2] == 0);
    assert(hsw_present_commit(&queue, spans, 3) == 2392 && !queue.pending);
    hsw_present_damage(&queue, (struct desk_rect){0, 0, 1366, 768});
    uint64_t submitted = 0;
    unsigned batches = 0;
    while (queue.pending) {
        unsigned count = hsw_present_select(&queue, spans);
        assert(count == HSW_PRESENT_BATCH);
        uint64_t bytes = hsw_present_commit(&queue, spans, count);
        assert(bytes <= HSW_PRESENT_LIMIT_BYTES);
        submitted += bytes;
        assert(++batches <= 48);
    }
    assert(batches == 48 && submitted == 1366u * 768u * 4u);
    puts("desktop-presentation: PASS guarded span cap, edge width, partial completion, re-damage and full redraw");

    /* Exercise rapid input by keeping the old visible position and presenting
     * only the final target. The background can already have a full redraw. */
    struct hsw_present_visual old={.preview={252,70,608,373},.x=255,.y=80};
    struct hsw_present_visual latest=old;
    struct desk_rect window=old.preview;
    latest.preview=hsw_preview_target(window,346,115,1366,768);
    latest.preview=hsw_preview_target(window,508,211,1366,768);
    latest.x=511;latest.y=231;
    struct desk_rect urgent[10];
    unsigned changes=hsw_present_visual_damage(old,latest,urgent);
    assert(changes==10 && urgent[0].x==252 && urgent[4].x==508);
    assert(window.x==252 && window.y==70);
    hsw_present_damage(&queue,(struct desk_rect){0,0,1366,768});
    for(unsigned i=0;i<changes;i++) hsw_present_mark(&queue,urgent[i],true);
    assert(queue.pending==HSW_PRESENT_SPAN_COUNT && queue.priority_pending>HSW_PRESENT_BATCH &&
           queue.priority_pending<=180);
    unsigned urgent_batches=0;
    while(queue.priority_pending) {
        unsigned selected=hsw_present_select(&queue,spans);
        unsigned high=queue.priority_pending<selected?queue.priority_pending:selected;
        for(unsigned i=0;i<selected;i++) {
            unsigned id=spans[i];
            bool priority=(queue.priority[hsw_present_y(id)]&(1u<<(id%HSW_PRESENT_COLUMNS)))!=0;
            assert(priority==(i<high));
        }
        assert(hsw_present_commit(&queue,spans,selected)<=HSW_PRESENT_LIMIT_BYTES);
        urgent_batches++;
    }
    assert(urgent_batches==2 && queue.pending==HSW_PRESENT_SPAN_COUNT-2*HSW_PRESENT_BATCH);
    struct desk_rect edge_preview=hsw_preview_target(window,1500,-500,1366,768);
    assert(edge_preview.x==752 && edge_preview.y==44);
    struct desk_rect marks[4];
    hsw_preview_marks(edge_preview,marks);
    for(unsigned i=0;i<4;i++) {
        assert(marks[i].x>=0 && marks[i].x+marks[i].w<=1366 &&
               marks[i].y>=0 && marks[i].y+marks[i].h<=768);
    }
    struct hsw_present_visual cancelled=latest;
    assert(!hsw_preview_finish(&cancelled.preview,&window,false));
    assert(window.x==252 && window.y==70);
    assert(hsw_present_visual_damage(latest,cancelled,urgent)==4 && urgent[0].x==508);
    assert(hsw_preview_finish(&latest.preview,&window,true) && window.x==508 && window.y==211);
    assert(!hsw_preview_finish(&latest.preview,&window,true));
    puts("desktop-presentation: PASS priority spans, coalesced preview, clipped corners, cancel cleanup and one release commit");

    struct srv_key_event key = {.time_us=100, .codepoint='v', .flags=SRV_KEY_DOWN_EVENT};
    assert(!hsw_present_visibility_key(0,&key) && !hsw_present_visibility_key(100,&key));
    assert(!hsw_present_visibility_key(110,&key) && hsw_present_visibility_key(90,&key));
    key.flags|=SRV_KEY_REPEAT;
    assert(!hsw_present_visibility_key(90,&key));
    key.flags=0;
    assert(!hsw_present_visibility_key(90,&key));
    key.flags=SRV_KEY_DOWN_EVENT;key.codepoint='V';key.modifiers=SRV_KEY_SHIFT;
    assert(hsw_present_visibility_key(90,&key));
    key.modifiers=SRV_KEY_CTRL;
    assert(!hsw_present_visibility_key(90,&key));
    key.modifiers=0;key.codepoint='b';
    assert(!hsw_present_visibility_key(90,&key));
    puts("desktop-presentation: PASS fresh visibility acknowledgement after card readiness");
}
