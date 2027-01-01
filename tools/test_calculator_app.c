#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../userspace/apps/desktools/calculator_app.c"
static struct tool t;
static int clipboard_fail;
long srv_ticks(void) { return 1; }
void srv_puts(const char *text) { (void)text; }
void tool_status(struct tool *tool,const char *text) { snprintf(tool->status,sizeof(tool->status),"%s",text);tool->window.dirty=1; }
int desk_clipboard_copy(struct desk_clipboard_client *clip,uint64_t server,const void *data,size_t length,uint64_t tick) {
    (void)server;(void)tick;if(clipboard_fail) return -1;memcpy(t.clipboard,data,length);t.clipboard[length]=0;clip->mode=1;return 0;
}
static void action(unsigned id) { tool_calculator_action(&t,(struct desk_action){id,DESK_WIDGET_ACTIVATED}); }
static void expression(const char *s) { assert(desk_text_buffer_set(&t.body_text,s,strlen(s))==1); }
static void choice(int index) { desk_list_select(&t.calc_choices,index);action(CALC_CHOICE); }
static void paint(int w,int h) {
    t.window.width=w;t.window.height=h;tool_calculator_layout(&t);
    static uint32_t full[640*520],tiles[640*520];memset(full,0,sizeof(full));memset(tiles,0,sizeof(tiles));
    struct desk_canvas a,b;desk_canvas_init(&a,full,w,h,640);desk_canvas_init(&b,tiles,w,h,640);
    desk_ui_draw(&a,&t.ui,&desk_theme_quiet);tool_calculator_draw(&t,&a);
    for(int y=0;y<h;y+=31) for(int x=0;x<w;x+=29) { desk_clip(&b,(struct desk_rect){x,y,29,31});struct desk_rect clip=b.clip;desk_ui_draw(&b,&t.ui,&desk_theme_quiet);tool_calculator_draw(&t,&b);assert(!memcmp(&clip,&b.clip,sizeof(clip))); }
    assert(!memcmp(full,tiles,sizeof(full)));
    for(int y=0;y<520;y++) for(int x=0;x<640;x++) if(x>=w || y>=h) assert(!full[y*640+x]);
}
int main(void) {
    t.role=DESK_APP_CALCULATOR;t.window.width=640;t.window.height=520;
    desk_ui_init(&t.ui);assert(!desk_text_buffer_init(&t.body_text,t.body_store[0],t.body_store[1],CALC_EXPRESSION_BYTES));
    desk_edit_init(&t.body,&t.body_text,0);tool_calculator_init(&t);tool_calculator_layout(&t);desk_ui_focus(&t.ui,TOOL_BODY);
    assert(t.ui.count==DESK_UI_MAX_CONTROLS && !t.calc_history.body.enabled && t.calc_keys.w==608);
    assert(t.buttons[1].frame.x==t.calc_keys.x && t.buttons[1].frame.y==t.calc_keys.y);
    assert(t.buttons[0].frame.x==t.buttons[10].frame.x && t.buttons[0].frame.y==t.buttons[20].frame.y);
    expression("2 + 3 * 4");action(CALC_EVALUATE);assert(t.calc_value.valid && t.calc_just_evaluated && !strcmp(t.calc_result,"14") && t.calc_count==1);
    assert(t.body_text.anchor==0 && t.body_text.caret==t.body_text.length);
    action(CALC_KEY_FIRST+11);assert(!strcmp(t.body_text.data,"(14)*"));action(CALC_KEY_FIRST+13);action(CALC_EVALUATE);assert(!strcmp(t.calc_result,"28") && t.calc_count==2);
    action(CALC_EVALUATE);assert(t.calc_count==2);
    action(CALC_COPY);assert(!strcmp(t.clipboard,"28") && t.clip_action==DESK_EDIT_COPY && t.clip_target==CALC_COPY);
    t.clip.mode=0;action(CALC_USE);assert(!strcmp(t.body_text.data,"28") && !t.calc_just_evaluated);
    action(CALC_KEY_FIRST+18);assert(!strcmp(t.body_text.data,"-(28)"));action(CALC_EVALUATE);assert(!strcmp(t.calc_result,"-28"));
    action(CALC_KEY_FIRST+6);assert(!strcmp(t.body_text.data,"9"));action(CALC_EVALUATE);assert(!strcmp(t.calc_result,"9"));
    struct srv_key_event key={.flags=SRV_KEY_DOWN_EVENT,.codepoint='+',.usage=0x2e,.modifiers=SRV_KEY_SHIFT};assert(tool_calculator_key(&t,&key));assert(!strcmp(t.body_text.data,"(9)+"));
    action(CALC_KEY_FIRST+3);assert(!strcmp(t.body_text.data,"(9)+9"));action(CALC_EVALUATE);assert(!strcmp(t.calc_result,"18"));
    action(CALC_KEY_FIRST+2);assert(!t.body_text.length);
    expression("1/0");action(CALC_EVALUATE);assert(strstr(t.status,"zero") && !strcmp(t.calc_result,"18"));
    expression("1e99999999999");action(CALC_EVALUATE);assert(strstr(t.status,"range"));
    for(unsigned i=0;i<30;i++) { char text[32];snprintf(text,sizeof(text),"%u+1",i);expression(text);action(CALC_EVALUATE); }
    assert(t.calc_count==CALC_HISTORY_LIMIT && !strcmp(t.calc_entries[0].expression,"29+1") && !strcmp(t.calc_entries[15].expression,"14+1"));
    action(CALC_PANEL_BUTTON);desk_list_select(&t.calc_history.body,5);action(CALC_HISTORY);assert(!strcmp(t.body_text.data,"24+1") && !strcmp(t.calc_result,"25"));
    char full[256];memset(full,'1',255);full[255]=0;expression(full);size_t length=t.body_text.length;action(CALC_KEY_FIRST+18);assert(t.body_text.length==length && !strcmp(t.body_text.data,full));
    clipboard_fail=1;action(CALC_COPY);assert(strstr(t.status,"unavailable"));clipboard_fail=0;
    paint(640,520);paint(280,240);assert(!t.calc_keys.h && !t.calc_history.body.enabled && t.buttons[0].enabled && t.buttons[1].enabled && !t.buttons[2].enabled && t.buttons[3].enabled);
    action(CALC_MEM_STORE);action(CALC_CLEAR);assert(!t.calc_value.valid && !t.body_text.length && t.calc_count==CALC_HISTORY_LIMIT && !t.buttons[3].enabled);
    action(CALC_MEM_RECALL);assert(!strcmp(t.body_text.data,"25"));
    expression("1/3");action(CALC_EVALUATE);action(CALC_USE);assert(!strcmp(t.body_text.data,"0.33333333333333331"));
    action(CALC_PANEL_BUTTON);assert(t.calc_history.body.enabled && !t.body.enabled);
    action(CALC_CLEAR_HISTORY);assert(!t.calc_count);action(CALC_PANEL_BUTTON);
    action(CALC_FOR_SCIENTIFIC);assert(!strcmp(t.body_text.data,"0.33333333333333331"));
    expression("sin(30)");action(CALC_EVALUATE);assert(!strcmp(t.calc_result,"0.5"));
    action(CALC_ANGLE);expression("cos(pi)");action(CALC_EVALUATE);assert(!strcmp(t.calc_result,"-1"));
    paint(640,520);paint(280,240);
    paint(480,416);
    assert(t.calc_keys.w==(480-32)*65/100 && t.calc_aux[0].frame.x>t.calc_keys.x+t.calc_keys.w);
    action(CALC_CLEAR);expression("0");action(CALC_AUX_FIRST+1);action(CALC_EVALUATE);assert(!strcmp(t.calc_result,"1"));
    action(CALC_FOR_PROGRAMMER);assert(!t.body_text.length);
    assert(!t.calc_aux[5].enabled && t.calc_aux[5].frame.w);
    action(CALC_BASE);choice(3);action(CALC_WIDTH);choice(0);
    assert(t.calc_aux[10].enabled);action(CALC_AUX_FIRST+10);action(CALC_AUX_FIRST+10);action(CALC_EVALUATE);assert(!strcmp(t.calc_result,"0xFF"));
    action(CALC_BASE);choice(2);assert(!strcmp(t.calc_result,"255"));
    action(CALC_SIGN);assert(!strcmp(t.calc_result,"-1"));
    paint(640,520);paint(280,240);
    action(CALC_BITS);action(CALC_AUX_FIRST);assert(!strcmp(t.calc_result,"127"));
    paint(280,240);assert(!t.calc_tabs.frame.w);action(CALC_PANEL_BUTTON);
    action(CALC_FOR_CONVERT);action(CALC_CATEGORY);choice(4);action(CALC_FROM);choice(1);action(CALC_TO);choice(0);
    paint(640,520);assert(t.calc_keys.h && t.calc_aux[0].frame.x>t.calc_keys.x+t.calc_keys.w);
    action(CALC_KEY_FIRST+14);action(CALC_KEY_FIRST+13);action(CALC_EVALUATE);assert(!strcmp(t.calc_result,"0"));
    action(CALC_SWAP);assert(!strcmp(t.calc_result,"32"));
    action(CALC_COPY);assert(!strcmp(t.clipboard,"32"));t.clip.mode=0;
    paint(640,520);paint(280,240);
    action(CALC_PANEL_BUTTON);desk_list_select(&t.calc_history.body,1);action(CALC_HISTORY);
    assert(t.calc_settings.mode==CALC_CONVERT && t.calc_settings.conversion.from==1 && !strcmp(t.calc_result,"0"));
    action(CALC_FOR_SCIENTIFIC);assert(!strcmp(t.body_text.data,"cos(0)"));
    puts("calculator-app: PASS keypad, full-precision chaining, memory, all modes, history recall, clipboard, and normal and compact drawing");
}
