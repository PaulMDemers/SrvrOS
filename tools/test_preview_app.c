#define main preview_main
#include "../userspace/apps/deskview/deskview.c"
#undef main
#include <assert.h>
#include <srvros/desktop_apps.h>
#include <sys/mman.h>
static unsigned sketch_launches;
int desk_app_launch_file(struct desk_app *window,unsigned application,const char *path,struct desk_file_identity identity) {
    assert(window==&app.window && application==DESK_APP_SKETCH && !strcmp(path,"/fat/pictures/test.png"));
    assert(identity.device==12 && identity.inode==11);
    sketch_launches++;return 0;
}
long srv_ticks(void) { return 0; }
long srv_monotonic_us(void) { return 100; }
void srv_puts(const char *text) { (void)text; }
int desk_file_job_start(struct desk_file_job *j,unsigned op,const char *path,
    const void *data,size_t length,unsigned flags,uint32_t crc) {
    assert(op==DESK_FILE_LIST && !data && !length && !flags && !crc && !j->busy);
    j->busy=1;j->request.id=++j->next_id;j->request.operation=op;strcpy(j->request.path,path);return 0;
}
static uint32_t *pixels(unsigned w,unsigned h) {
    uint32_t *p=mmap(NULL,(size_t)w*h*4,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);assert(p!=MAP_FAILED);
    for(unsigned i=0;i<w*h;i++) p[i]=0xff000000u|i*37;
    return p;
}
int main(void) {
    assert(desk_dock_count()==6 && !desk_application_info(0) && !desk_application_info(DESK_APP_COUNT+1));
    assert(!desk_application_info(DESK_APP_PREVIEW)->dock && !strcmp(desk_application_info(DESK_APP_PREVIEW)->program,"/fat/bin/deskview"));
    assert(desk_application_for_path("/fat/Photo.JPEG")==DESK_APP_PREVIEW && desk_application_for_path("/fat/Photo.PNG")==DESK_APP_PREVIEW);
    assert(desk_application_for_path("/fat/Photo.bmp")==DESK_APP_PREVIEW && desk_application_for_path("/fat/Photo.png.txt")==DESK_APP_TEXT);
    assert(desk_application_for_path("/folder.png/file")==DESK_APP_TEXT && desk_application_for_path("plain")==DESK_APP_TEXT);
    struct desk_file_entry records[3]={{.name="z.txt",.device=12,.inode=2,.size=12},{.name="folder",.device=12,.inode=3,.directory=1},{.name="a.txt",.device=12,.inode=1,.size=0}};
    assert(desk_listing_decode(app.entries,app.items,app.details,records,sizeof(records),3)==3);
    assert(app.entries[0].directory && !strcmp(app.entries[1].name,"a.txt") && !strcmp(app.details[2],"12 bytes"));
    struct desk_file_entry saved[3];memcpy(saved,app.entries,sizeof(saved));
    strcpy(records[0].name,"a.txt");assert(desk_listing_decode(app.entries,app.items,app.details,records,sizeof(records),3)<0 && !memcmp(saved,app.entries,sizeof(saved)));
    strcpy(records[0].name,"bad/name");assert(desk_listing_decode(app.entries,app.items,app.details,records,sizeof(records),3)<0);
    strcpy(records[0].name,"bad\nname");assert(desk_listing_decode(app.entries,app.items,app.details,records,sizeof(records),3)<0);
    assert(desk_listing_decode(app.entries,app.items,app.details,NULL,0,0)==0);
    initialize();
    app.window.width=760;app.window.height=520;app.window.focused=1;layout();
    assert(app.buttons[0].enabled && !app.buttons[1].enabled && !app.buttons[2].enabled);
    app.image_job.busy=1;layout();assert(!app.buttons[0].enabled && app.buttons[1].enabled);
    app.image_job.busy=0;app.image_job.ready=1;app.image_job.response=(struct desk_image_response){.width=64,.height=48,.file={11,300,20,12}};
    app.image_job.pixels=pixels(64,48);strcpy(app.pending_path,"/fat/pictures/test.png");image_finish(1);
    assert(app.pixels && app.view.pixels==app.pixels && app.view.width==64 && app.view.height==48 && app.title_dirty);
    assert(!strcmp(app.path,app.pending_path) && app.buttons[2].enabled && app.view.focused);
    uint32_t *original=app.pixels;app.image_job.response.status=DESK_IMAGE_FORMAT;image_finish(1);
    assert(app.pixels==original && app.view.pixels==original && strstr(app.status,"decoded"));
    assert(view_scale()==4*VIEW_ONE && app.view.fit && !app.buttons[5].enabled);
    assert(zoom(-1) && view_scale()==2*VIEW_ONE && !app.view.fit);
    desk_image_fit(&app.view);app.window.width=280;app.window.height=240;layout();
    assert(view_scale()==4*VIEW_ONE && !zoom(1) && app.view.fit);
    assert(app.visible && app.buttons[6].enabled && app.panel.h==85);
    struct desk_widget_event press={.type=DESK_WIDGET_POINTER,.x=app.buttons[6].frame.x+4,.y=app.buttons[6].frame.y+4,.down=1,.pressed=1};
    assert(desk_ui_pointer(&app.ui,press,0).id==VIEW_SKETCH && !app.view.dragging);
    overlay_tick(app.hide_at);assert(app.visible); /* Capture holds the overlay. */
    struct desk_widget_event release=press;release.pressed=release.down=0;
    struct desk_action edit=desk_ui_pointer(&app.ui,release,0);
    assert(edit.id==VIEW_SKETCH && edit.flags&DESK_WIDGET_ACTIVATED);
    edit_in_sketch();assert(sketch_launches==1);
    app.hover=1;overlay_tick(app.hide_at);assert(app.visible);
    app.hover=0;overlay_tick(app.hide_at-1);assert(app.visible);
    overlay_tick(app.hide_at);assert(!app.visible && app.view.focused && !app.status[0]);
    for(unsigned i=0;i<TOOL_COUNT;i++) assert(!app.buttons[i].enabled && !app.buttons[i].frame.w);
    assert(desk_ui_pointer(&app.ui,press,0).id==VIEW_IMAGE && app.view.dragging);
    desk_ui_pointer(&app.ui,release,0);
    reveal(500);app.keyboard=1;
    desk_ui_key(&app.ui,&(struct srv_key_event){.usage=SRV_KEY_TAB,.flags=SRV_KEY_DOWN_EVENT});
    overlay_tick(app.hide_at);assert(app.visible && app.buttons[0].focused);
    app.keyboard=0;
    image_finish(-1);assert(app.pixels==original && strstr(app.status,"previous image"));
    app.image_job.response=(struct desk_image_response){.width=128,.height=128};app.image_job.pixels=pixels(128,128);app.image_job.ready=1;
    strcpy(app.pending_path,"/fat/second.png");image_finish(1);assert(app.pixels!=original && app.view.width==128);
    static uint32_t full[980*660],tiled[980*660];struct desk_canvas a,b;
    const int sizes[][2]={{760,520},{280,240},{400,320},{960,640}};
    for(unsigned mode=0;mode<4;mode++) {
        app.window.width=sizes[mode][0];app.window.height=sizes[mode][1];layout();
        for(unsigned i=0;i<TOOL_COUNT;i++) {
            struct desk_rect r=app.buttons[i].frame;
            if(i==1) { assert(!r.w);continue; }
            assert(r.w>0 && r.x>=12 && r.x+r.w<=sizes[mode][0]-12 && r.y>0 && r.y+r.h<=sizes[mode][1]-12);
            for(unsigned j=0;j<i;j++) { struct desk_rect overlap=desk_intersect(r,app.buttons[j].frame);assert(!overlap.w || !overlap.h); }
        }
        assert(app.view.frame.w==sizes[mode][0] && app.view.frame.h==sizes[mode][1]);
        if(mode==1) {
            assert(view_scale()==238u*VIEW_ONE/128 && app.view.fit);
            assert(zoom(1) && view_scale()==2*VIEW_ONE);
            desk_image_fit(&app.view);assert(zoom(-1) && view_scale()==VIEW_ONE);
            zoom(1);desk_image_scroll(&app.view,15,20);status(image_error(DESK_IMAGE_LIMIT));
        }
        memset(full,0,sizeof(full));memset(tiled,0,sizeof(tiled));desk_canvas_init(&a,full,sizes[mode][0],sizes[mode][1],980);desk_canvas_init(&b,tiled,sizes[mode][0],sizes[mode][1],980);
        draw(&a);
        for(int y=0;y<sizes[mode][1];y+=73) for(int x=0;x<sizes[mode][0];x+=89) { desk_clip(&b,(struct desk_rect){x,y,89,73});draw(&b); }
        assert(!memcmp(full,tiled,sizeof(full)));
        for(unsigned y=0;y<660;y++) for(unsigned x=0;x<980;x++) if(x>=(unsigned)sizes[mode][0] || y>=(unsigned)sizes[mode][1]) assert(!full[y*980+x]);
    }
    assert(!desk_chooser_open(&app.chooser,DESK_PICKER_OPEN,"/fat",""));app.picker_open=1;
    browse();assert(app.file_job.busy && app.chooser.pending);original=app.pixels;
    picker_close();assert(!app.picker_open && app.chooser.pending && app.file_job.busy);
    assert(desk_chooser_open(&app.chooser,DESK_PICKER_OPEN,"/other","")<0);
    app.file_job.busy=0;app.file_job.response=(struct desk_file_response){0};file_finish(1);
    assert(!app.chooser.pending && !app.picker_open && app.pixels==original && app.view.pixels==original);
    assert(!desk_chooser_open(&app.chooser,DESK_PICKER_OPEN,"/fat",""));app.picker_open=1;browse();
    app.file_job.busy=0;file_finish(-1);
    assert(app.picker_open && !app.chooser.pending && !app.picker.busy && app.pixels==original);
    picker_close();desk_image_pixels_release(app.pixels,app.view.width,app.view.height);
    puts("preview-app: PASS image retention, chooser cancel/drain/reopen/error, loading controls, auto-hide overlay, keyboard and pointer capture, enlarged fit and zoom, compact/full layout, tiled rendering and stride guards");
}
