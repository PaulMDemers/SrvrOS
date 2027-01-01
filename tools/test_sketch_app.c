#define _DEFAULT_SOURCE
#define main sketch_main
#include "../userspace/apps/desksketch/desksketch.c"
#undef main
#include <assert.h>
static int canceled,save_failed,save_starts;static char copied[16];
long srv_ticks(void) { return 7; }
long srv_getpid(void) { return 42; }
void srv_puts(const char *text) { (void)text; }
int desk_app_cancel_close(struct desk_app *w) { (void)w;canceled++;return 0; }
void desk_image_job_init(struct desk_image_job *j) { *j=(struct desk_image_job){0}; }
int desk_image_job_start(struct desk_image_job *j,const char *path,uint64_t now) { (void)path;(void)now;j->busy=1;return 0; }
void desk_image_job_cancel(struct desk_image_job *j) { j->busy=0; }
uint32_t *desk_image_job_take(struct desk_image_job *j) { uint32_t *p=j->pixels;j->pixels=NULL;return p; }
void desk_image_pixels_release(uint32_t *p,uint32_t w,uint32_t h) { if(p) munmap(p,(size_t)w*h*4); }
void desk_capture_job_init(struct desk_capture_job *j) { *j=(struct desk_capture_job){0}; }
int desk_capture_job_start(struct desk_capture_job *j,const uint32_t *pixels,uint32_t w,uint32_t h,const char *path) {
    assert(pixels==app.bitmap.pixels && w==app.bitmap.width && h==app.bitmap.height);if(save_failed) return -1;j->busy=1;strcpy(j->request.path,path);save_starts++;return 0;
}
int desk_file_job_init(struct desk_file_job *j) { *j=(struct desk_file_job){0};return 0; }
void desk_file_job_close(struct desk_file_job *j) { j->busy=0; }
int desk_file_job_start(struct desk_file_job *j,unsigned op,const char *path,const void *data,size_t len,unsigned flags,uint32_t crc) {
    (void)data;(void)len;(void)flags;(void)crc;assert(op==DESK_FILE_LIST);j->busy=1;strcpy(j->request.path,path);return 0;
}
void desk_clipboard_init(struct desk_clipboard_client *c,void *buffer) { *c=(struct desk_clipboard_client){.buffer=buffer}; }
int desk_clipboard_copy(struct desk_clipboard_client *c,uint64_t server,const void *data,size_t length,uint64_t tick) {
    (void)server;(void)tick;assert(length<sizeof(copied));memcpy(copied,data,length);copied[length]=0;c->mode=1;return 0;
}
int desk_clipboard_paste(struct desk_clipboard_client *c,uint64_t server,uint64_t tick) { (void)c;(void)server;(void)tick;return -1; }
static void dot(int x) { assert(!desk_bitmap_begin(&app.bitmap));desk_bitmap_line(&app.bitmap,x,0,x,0,0,1);assert(desk_bitmap_commit(&app.bitmap)); }
static const struct desk_menu_item *item(unsigned id) {
    for(unsigned i=0;i<app.toolbar.count;i++) if(app.toolbar.items[i].id==id) return &app.toolbar.items[i];
    assert(0);return NULL;
}
static void click(int x,int y) {
    pointer((struct desk_widget_event){.type=DESK_WIDGET_POINTER,.pressed=1,.down=1,.x=x,.y=y},0);
    pointer((struct desk_widget_event){.type=DESK_WIDGET_POINTER,.x=x,.y=y},1);
}
static void test_tools(void) {
    const uint32_t original[]={0xff112233,0xff112233,0xffffffff,0xff112233,0xffffffff,0xff112233};
    assert(!document(3,2,original));app.window.width=280;app.window.height=240;layout();
    assert(app.toolbar.more.enabled && app.toolbar.overflow_count);
    struct desk_rect more=app.toolbar.more.frame;
    click(more.x+3,more.y+3);assert(desk_ui_flyout_active(&app.ui));
    key(&(struct srv_key_event){.flags=SRV_KEY_DOWN_EVENT,.codepoint='f'});
    assert(app.tool==SK_PEN && desk_ui_flyout_active(&app.ui));
    key(&(struct srv_key_event){.flags=SRV_KEY_DOWN_EVENT,.usage=SRV_KEY_ENTER});
    assert(!desk_ui_flyout_active(&app.ui) && app.tool==SK_FILL && (item(SK_FILL)->flags&DESK_MENU_CHECKED));
    char hint[96];tool_hint(hint,sizeof(hint));assert(strstr(hint,"Fill"));
    key(&(struct srv_key_event){.flags=SRV_KEY_DOWN_EVENT,.codepoint='+'});
    assert(app.paint.view.scale==2*65536);
    int x=app.paint.view.frame.x+(app.paint.view.frame.w-6)/2,y=app.paint.view.frame.y+(app.paint.view.frame.h-4)/2;
    click(x,y);assert(desk_bitmap_revision(&app.bitmap)==2);
    assert(app.bitmap.pixels[0]==0xff123456 && app.bitmap.pixels[1]==0xff123456 && app.bitmap.pixels[3]==0xff123456);
    assert(app.bitmap.pixels[2]==0xffffffff && app.bitmap.pixels[4]==0xffffffff && app.bitmap.pixels[5]==0xff112233);
    click(x,y);assert(desk_bitmap_revision(&app.bitmap)==2);
    assert(desk_bitmap_undo(&app.bitmap) && !memcmp(original,app.bitmap.pixels,sizeof(original)));
    assert(desk_bitmap_redo(&app.bitmap));
    key(&(struct srv_key_event){.flags=SRV_KEY_DOWN_EVENT,.codepoint='i'});
    click(x+4,y+2);assert(app.color==0x112233 && desk_bitmap_revision(&app.bitmap)==2);
    key(&(struct srv_key_event){.flags=SRV_KEY_DOWN_EVENT,.codepoint='e'});
    key(&(struct srv_key_event){.flags=SRV_KEY_DOWN_EVENT,.codepoint='['});
    key(&(struct srv_key_event){.flags=SRV_KEY_DOWN_EVENT,.codepoint='['});
    assert(app.paint.size==1 && app.size.value==1 && (item(SK_SMALLER)->flags&DESK_MENU_DISABLED));
    click(x,y);assert(app.bitmap.pixels[0]==0xffffffff && app.bitmap.pixels[1]==0xff123456 && desk_bitmap_revision(&app.bitmap)==3);
    assert(desk_bitmap_undo(&app.bitmap) && app.bitmap.pixels[0]==0xff123456);
    assert(desk_bitmap_redo(&app.bitmap) && app.bitmap.pixels[0]==0xffffffff);
    key(&(struct srv_key_event){.flags=SRV_KEY_DOWN_EVENT,.codepoint='b'});
    assert(app.paint.color==0x112233 && app.tool==SK_PEN);
    click(app.swatch.x+2,app.swatch.y+2);assert(app.color_open && app.colors.color==app.color);
    color_action((struct desk_action){DESK_COLOR_CANCEL,DESK_WIDGET_ACTIVATED});
}
int main(void) {
    initialize();assert(!document(64,48,NULL));app.window.width=800;app.window.height=560;app.window.focused=1;layout();desk_ui_focus(&app.ui,SK_CANVAS);
    assert(app.toolbar.count==STRIP_COUNT && app.paint.view.focused && app.toolbar.buttons[0].enabled);
    assert((item(SK_UNDO)->flags&DESK_MENU_DISABLED) && (item(SK_PEN)->flags&DESK_MENU_CHECKED));
    assert(bmp_path("/fat/a.BMP") && !bmp_path("/fat/a.png") && !bmp_path("/fat/a.bmp.old"));
    dot(0);request(SK_CLOSE);assert(app.dialog_operation==SK_CLOSE && !app.quit && !app.ui.active);
    dialog_action((struct desk_action){SK_KEEP,DESK_WIDGET_ACTIVATED});assert(!app.dialog_operation && !app.quit && canceled==1 && app.ui.active);
    request(SK_NEW);dialog_action((struct desk_action){SK_SAVE_FIRST,DESK_WIDGET_ACTIVATED});assert(app.after_save==SK_NEW && app.picker_mode==DESK_PICKER_SAVE && app.file_job.busy);
    picker_action((struct desk_picker_result){.operation=DESK_PICKER_CANCEL});assert(!app.after_save && !app.picker_mode && desk_bitmap_dirty(&app.bitmap));
    app.file_job.busy=0;save_image("/fat/first.bmp");uint64_t first=app.save_revision;assert(save_starts==1 && app.save_job.busy && !(item(SK_COLOR)->flags&DESK_MENU_DISABLED) && (item(SK_SAVE)->flags&DESK_MENU_DISABLED) && app.paint.view.enabled);
    dot(1);app.save_job.busy=0;save_finish(1);assert(app.bitmap.saved_revision==first && desk_bitmap_dirty(&app.bitmap) && !strcmp(app.path,"/fat/first.bmp"));
    assert(desk_bitmap_undo(&app.bitmap) && !desk_bitmap_dirty(&app.bitmap));assert(desk_bitmap_redo(&app.bitmap));
    save_image("/fat/exists.bmp");app.save_job.busy=0;app.save_job.response.status=DESK_CAPTURE_EXISTS;save_finish(1);assert(desk_bitmap_dirty(&app.bitmap) && !strcmp(app.path,"/fat/first.bmp") && strstr(app.status,"exists"));
    app.save_job.response.status=0;save_image("/fat/latest.bmp");request(SK_CLOSE);assert(app.after_save==SK_CLOSE && !app.quit);app.save_job.busy=0;save_finish(1);assert(!desk_bitmap_dirty(&app.bitmap) && app.after_save==SK_CLOSE && !app.quit);app.after_save=0;
    save_failed=1;save_image("/fat/failure.bmp");assert(!app.save_job.busy && !app.after_save);save_failed=0;
    action((struct desk_action){SK_COLOR,DESK_WIDGET_ACTIVATED});assert(app.color_open);desk_color_panel_open(&app.colors,0x123456);
    color_action((struct desk_action){DESK_COLOR_COPY,DESK_WIDGET_ACTIVATED});assert(!strcmp(copied,"#123456"));app.clipboard.mode=0;
    color_action((struct desk_action){DESK_COLOR_CANCEL,DESK_WIDGET_ACTIVATED});assert(!app.color_open && app.paint.color==0x292e2b);
    action((struct desk_action){SK_COLOR,DESK_WIDGET_ACTIVATED});desk_color_panel_open(&app.colors,0x123456);color_action((struct desk_action){DESK_COLOR_ACCEPT,DESK_WIDGET_ACTIVATED});assert(app.paint.color==0x123456);
    load_image("/fat/source.png",(struct desk_file_identity){12,11});
    assert(app.image_job.request.file.device==12 && app.image_job.request.file.inode==11);
    app.image_job.busy=0;
    void *old=app.arena;app.image_job.response.status=DESK_IMAGE_FORMAT;image_finish(1);assert(app.arena==old);
    app.image_job.response=(struct desk_image_response){.width=2,.height=1};app.image_job.pixels=mmap(NULL,8,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);assert(app.image_job.pixels!=MAP_FAILED);app.image_job.pixels[0]=0;app.image_job.pixels[1]=0xff38644f;strcpy(app.pending_path,"/fat/source.png");image_finish(1);
    assert(app.bitmap.width==2 && app.bitmap.height==1 && app.bitmap.pixels[0]==0xffffffff && app.bitmap.pixels[1]==0xff38644f && !desk_bitmap_dirty(&app.bitmap));
    assert(!document(64,48,NULL));dot(0);app.file_job.busy=1;request(SK_CLOSE);assert(app.after_save==SK_CLOSE && !app.dialog_operation && !app.quit);app.after_save=0;app.file_job.busy=0;
    test_tools();
    static uint32_t full[980*660],tiled[980*660];const int sizes[][2]={{800,560},{280,240},{400,320},{960,640}};
    for(unsigned mode=0;mode<8;mode++) {
        int w=sizes[mode/2][0],h=sizes[mode/2][1];app.window.width=w;app.window.height=h;app.window.preferences_valid=1;app.window.preferences.text_size=mode%2?20:16;
        app.theme.body=mode%2?&desk_font_20:&desk_font_16;layout();
        assert(app.toolbar.visible+app.toolbar.overflow_count==STRIP_COUNT);
        int edge=6;
        for(unsigned i=0;i<STRIP_COUNT;i++) {
            struct desk_rect r=app.toolbar.buttons[i].frame;
            if(i>=app.toolbar.visible) { assert(!r.w && !app.toolbar.buttons[i].enabled);continue; }
            assert(r.x>=edge && r.x+r.w<=w-6 && r.w>=desk_text_width(app.theme.body,app.toolbar.items[i].label)+8);
            edge=r.x+r.w;
        }
        if(app.toolbar.overflow_count) assert(app.toolbar.more.enabled && app.toolbar.more.frame.x>=edge && app.toolbar.more.frame.x+app.toolbar.more.frame.w<=w-6);
        assert(app.size.frame.y+app.size.frame.h<=app.paint.view.frame.y && app.paint.view.frame.h>=116);
        if(mode==2) { action((struct desk_action){SK_MORE,DESK_WIDGET_ACTIVATED});assert(desk_ui_flyout_active(&app.ui)); }
        if(mode%2) { app.color_open=1;desk_color_panel_open(&app.colors,app.paint.color);layout(); }
        memset(full,0,sizeof(full));memset(tiled,0,sizeof(tiled));struct desk_canvas a,b;desk_canvas_init(&a,full,w,h,980);desk_canvas_init(&b,tiled,w,h,980);draw(&a);
        for(int y=0;y<h;y+=73) for(int x=0;x<w;x+=89) { desk_clip(&b,(struct desk_rect){x,y,89,73});draw(&b); }
        assert(!memcmp(full,tiled,sizeof(full)));app.color_open=0;
        for(unsigned y=0;y<660;y++) for(unsigned x=0;x<980;x++) if(x>=(unsigned)w || y>=(unsigned)h) assert(!full[y*980+x]);
    }
    munmap(app.arena,app.arena_bytes);
    puts("sketch-app: PASS unsaved prompts, save/cancel/deferred close, saved-revision isolation during edits, existing-file failure, color drafts/copy, import retention, toolbar overflow, zoomed pick, four-way fill and eraser history and compact/larger/tiled drawing");
}
