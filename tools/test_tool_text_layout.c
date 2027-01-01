#include <assert.h>
#include <stdio.h>
#include "../userspace/apps/desktools/text_app.c"

static struct tool t;

int main(void) {
    desk_ui_init(&t.ui);
    desk_searchbar_init(&t.search);
    desk_text_buffer_init(&t.path_text,t.path_store[0],t.path_store[1],sizeof(t.path_store[0]));
    desk_text_buffer_init(&t.body_text,t.body_store[0],t.body_store[1],sizeof(t.body_store[0]));
    desk_edit_init(&t.path,&t.path_text,0);
    desk_edit_init(&t.body,&t.body_text,1);
    text_controls(&t);
    t.body_size=16;
    for(int width=280;width<=840;width+=8) {
        t.window.width=width;t.window.height=width<480?300:480;
        tool_text_layout(&t);
        assert(t.text_tools.count==6 && t.text_tools.visible+t.text_tools.overflow_count==6);
        if(width==280)assert(t.text_tools.more.enabled && t.text_tools.overflow_count);
        if(width==840)assert(t.text_tools.visible==6 && !t.text_tools.more.enabled);
        assert(t.path.enabled && t.body.enabled && t.quick_find.enabled && t.find_next.enabled);
        assert(t.quick_find.frame.w>0 && t.quick_find.frame.x+t.quick_find.frame.w<t.find_next.frame.x);
        assert(t.quick_find.frame.y+t.quick_find.frame.h<t.body.frame.y && t.body.frame.h>0);
    }
    desk_text_buffer_set(t.quick_find.text,"needle",6);
    t.search_open=1;tool_text_layout(&t);
    assert(!t.quick_find.enabled && !t.find_next.enabled && t.search.query.enabled);
    assert(!strcmp(t.search.text.data,"needle"));
    desk_searchbar_replacing(&t.search,1);tool_text_layout(&t);
    assert(t.search.with.enabled && !t.path.enabled && !t.text_tools.buttons[0].enabled);
    t.search_open=0;t.job.busy=1;t.job.request.operation=DESK_FILE_READ;
    tool_text_layout(&t);
    assert(!t.body.enabled && !t.quick_find.enabled && !t.text_tools.buttons[1].enabled);
    t.job.busy=0;tool_text_layout(&t);
    assert(t.body.enabled && t.quick_find.enabled && t.text_tools.buttons[1].enabled);
    puts("Text layout PASS compact overflow, inline search, shared query, replacement and busy controls");
}
