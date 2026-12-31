#include <assert.h>
#include <srvros/desk_handoff.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <srvros/desk_app.h>
#include <srvros/desk_preferences.h>
#include <srvros/desk_connection.h>
#include <srvros/desk_application.h>
#include <srvros/gui.h>
#include <srvros/sys.h>

void __desk_app_surface_trace(struct desk_app *app,const char *stage,int begin) { (void)app;(void)stage;(void)begin; }

static uint64_t ticks=1,next_surface=10,source=42;
static int liveness_checks,alive=1,queued,full,created,destroyed,blits,sends,waits,wait_result,pixel_failure,surface_failure;
static unsigned pixel_allocs,pixel_frees;
static uint64_t surface_w,surface_h,blit_w,blit_h;
static const uint32_t *partial_pixels;
static uint32_t freed_w,freed_h;
static int refuse_canvas=1;static void *taken_canvas;static size_t taken_bytes;
static int take_canvas(void *context,void *address,size_t length) {
    assert(context==&taken_canvas && !taken_canvas);
    if(refuse_canvas)return -1;
    taken_canvas=address;taken_bytes=length;return 0;
}
int gui_wait(uint64_t server,uint64_t deadline) { assert(server==42 && deadline==10);waits++;return wait_result; }
static unsigned io_waits;
int gui_wait_io(struct srv_gui_wait *r) {
    assert(r->server==42 && r->abi_version==SRV_GUI_WAIT_VERSION && r->struct_size==sizeof(*r));
    assert(r->deadline_us==54321 && r->count==1 && r->fds[0].fd==7 && r->cancel_epoch==io_waits);
    r->cancel_epoch=++io_waits;r->ready=SRV_GUI_CANCELED|SRV_GUI_FD_READY;r->fds[0].revents=SRV_POLLIN;return 0;
}
static struct desk_packet incoming,last_sent;
long srv_ticks(void) { return ticks; }
int desk_process_alive(uint64_t pid) { assert(pid==42);liveness_checks++;return alive; }
uint32_t *desk_pixels_alloc(uint32_t w,uint32_t h) { pixel_allocs++;return pixel_failure?NULL:calloc((size_t)w*h,4); }
void desk_pixels_free(uint32_t *p,uint32_t w,uint32_t h) { if(p) { pixel_frees++;freed_w=w;freed_h=h; }free(p); }
struct desk_packet desk_packet_new(uint32_t type) {
    return (struct desk_packet){.window=DESK_DEFAULT_WINDOW,.type=type,.version=DESK_PROTOCOL_VERSION,.size=sizeof(struct desk_packet)};
}
int desk_send(uint64_t target,const struct desk_packet *p) {
    assert(target==0 || target==42);if(full) return -1;last_sent=*p;sends++;return 0;
}
int desk_receive(uint64_t *sender,struct desk_packet *p) {
    if(!queued) return 0;
    queued=0;*sender=source;*p=incoming;return 1;
}
int gui_surface_create(uint64_t w,uint64_t h,uint64_t flags,uint64_t *id) {
    assert(w>=280 && h>=240 && flags==DESK_SURFACE_STREAM);surface_w=w;surface_h=h;if(surface_failure)return -1;*id=next_surface++;created++;return 0;
}
int gui_surface_destroy(uint64_t id) { assert(id>=10);destroyed++;return 0; }
int gui_surface_blit(uint64_t id,uint64_t x,uint64_t y,uint64_t w,uint64_t h,const uint32_t *p,uint64_t stride) {
    assert(id>=10 && p);
    if(partial_pixels)assert(x==6 && y==8 && w==10 && h==12 && stride==800 && p==partial_pixels);
    else assert(x==0 && y==0 && w==stride && h>=240);
    blit_w=w;blit_h=h;blits++;return 0;
}
static void receive(unsigned type,uint64_t generation) {
    incoming=desk_packet_new(type);incoming.generation=generation;queued=1;
}
static void refused_resize(void) {
    struct desk_app a;struct desk_packet event;
    assert(!desk_app_open(&a,"Pressure",400,300) && !a.pixels);
    receive(DESK_CONFIGURE,1);incoming.width=400;incoming.height=300;
    assert(desk_app_poll(&a,&event)==2 && desk_app_poll(&a,&event)==1);
    uint32_t *pixels=a.pixels;uint64_t surface=a.surface;pixels[0]=77;
    for(unsigned phase=0;phase<2;phase++) {
        unsigned gen=2+phase*2;
        receive(DESK_CONFIGURE,gen);incoming.width=600;incoming.height=500;
        assert(desk_app_poll(&a,&event)==2);
        if(!phase)pixel_failure=1;else surface_failure=1;
        assert(desk_app_poll(&a,&event)==2 && !a.failed && a.pixels==pixels && a.surface==surface && pixels[0]==77);
        full=1;assert(desk_app_poll(&a,&event)>=0 && a.configure.generation==gen);
        full=0;assert(desk_app_poll(&a,&event)>=0 && last_sent.type==DESK_RESIZE_REFUSED && last_sent.generation==gen);
        pixel_failure=surface_failure=0;
        receive(DESK_CONFIGURE,gen);incoming.width=600;incoming.height=500;
        assert(desk_app_poll(&a,&event)==2 && a.configure.generation==a.generation); /* Stale. */
        receive(DESK_CONFIGURE,gen+1);incoming.width=400;incoming.height=300;
        assert(desk_app_poll(&a,&event)==2 && desk_app_poll(&a,&event)==1);
        assert(a.pixels==pixels && a.surface==surface && pixels[0]==77 && a.generation==gen+1);
    }
    struct desk_canvas canvas;pixels[0]=88;
    assert(desk_app_present(&a)==1);
    receive(DESK_RELEASE,a.generation);incoming.surface=surface;incoming.serial=a.pending+1;incoming.value=DESK_RELEASE_RETRY;
    assert(desk_app_poll(&a,&event)==2 && a.pending && !a.retry_after);
    incoming.serial=a.pending;queued=1;
    assert(desk_app_poll(&a,&event)==2 && !a.pending && a.dirty && !a.failed);
    assert(a.pixels==pixels && pixels[0]==88 && !desk_app_canvas(&a,&canvas));
    ticks+=4;assert(!desk_app_canvas(&a,&canvas));
    ticks++;assert(desk_app_canvas(&a,&canvas)==1 && desk_app_present(&a)==1 && !a.retry_after);
    receive(DESK_RELEASE,a.generation);incoming.surface=surface;incoming.serial=a.pending;
    assert(desk_app_poll(&a,&event)==2 && !a.pending && !a.dirty);
    desk_app_close(&a);
}
static void density_surfaces(void) {
    struct desk_app a;struct desk_packet event;struct desk_canvas canvas;
    assert(!desk_app_open(&a,"Density",400,300));
    receive(DESK_CONFIGURE,1);incoming.width=400;incoming.height=300;incoming.value=3;
    assert(desk_app_poll(&a,&event)==2 && !a.server && !a.configure.generation);
    receive(DESK_CONFIGURE,1);incoming.width=400;incoming.height=300;incoming.value=1;
    assert(desk_app_poll(&a,&event)==2 && desk_app_poll(&a,&event)==1);
    assert(a.scale==1 && surface_w==400 && surface_h==300);
    assert(desk_app_present(&a)==1 && last_sent.value==1);
    uint64_t old=a.surface;uint32_t *pixels=a.pixels;
    receive(DESK_CONFIGURE,2);incoming.width=400;incoming.height=300;incoming.value=2;
    assert(desk_app_poll(&a,&event)==2 && !desk_app_poll(&a,&event));
    assert(a.surface==old && a.pixels==pixels && a.pending);
    receive(DESK_RELEASE,1);incoming.surface=old;incoming.serial=a.pending;
    assert(desk_app_poll(&a,&event)==2 && desk_app_poll(&a,&event)==1);
    assert(a.scale==2 && a.width==400 && a.height==300 && a.surface!=old);
    assert(surface_w==800 && surface_h==600 && freed_w==400 && freed_h==300);
    assert(desk_app_canvas(&a,&canvas)==1 && canvas.width==400 && canvas.height==300);
    struct desk_rect damage={3,4,5,6};
    assert(desk_app_present_rect(&a,damage)==1 && last_sent.value==2 && last_sent.width==400 && last_sent.height==300);
    assert(blit_w==800 && blit_h==600);
    receive(DESK_RELEASE,2);incoming.surface=a.surface;incoming.serial=a.pending;assert(desk_app_poll(&a,&event)==2);
    a.dirty=1;partial_pixels=a.pixels+8*800+6;
    full=1;assert(!desk_app_present_rect(&a,damage) && a.dirty && !a.pending);
    full=0;assert(desk_app_present_rect(&a,damage)==1 && !a.dirty);
    partial_pixels=NULL;
    struct desk_commit_rect r;memcpy(&r,last_sent.text,sizeof(r));
    assert(r.tag==DESK_COMMIT_RECT_V1 && r.x==3 && r.y==4 && r.width==5 && r.height==6);
    receive(DESK_RELEASE,2);incoming.surface=a.surface;incoming.serial=a.pending;incoming.value=DESK_RELEASE_RETRY;
    assert(desk_app_poll(&a,&event)==2 && a.dirty);
    ticks+=5;assert(desk_app_canvas(&a,&canvas)==1 && desk_app_present_rect(&a,damage)==1);
    assert(blit_w==800 && blit_h==600);
    receive(DESK_RELEASE,2);incoming.surface=a.surface;incoming.serial=a.pending;assert(desk_app_poll(&a,&event)==2);
    pixels=a.pixels;old=a.surface;
    receive(DESK_CONFIGURE,3);incoming.width=400;incoming.height=300;incoming.value=1;
    assert(desk_app_poll(&a,&event)==2);pixel_failure=1;
    assert(desk_app_poll(&a,&event)==2 && a.pixels==pixels && a.surface==old && a.scale==2);
    assert(desk_app_poll(&a,&event)==0 && last_sent.type==DESK_RESIZE_REFUSED && last_sent.value==2);
    pixel_failure=0;desk_app_close(&a);assert(freed_w==800 && freed_h==600);
}
static int connection_receive(struct desk_connection *c,struct desk_app **target,struct desk_packet *event) {
    int r=0;for(int n=0;n<8 && queued;n++)r=desk_connection_poll(c,target,event);
    assert(!queued);return r;
}
static void connection_configure(struct desk_connection *c,struct desk_app *a) {
    struct desk_app *target;struct desk_packet event;
    receive(DESK_CONFIGURE,1);incoming.window=a->window;incoming.width=400;incoming.height=300;incoming.value=a->window==2?2:1;
    assert(connection_receive(c,&target,&event)==2);
    for(int n=0;n<8 && !a->surface;n++)desk_connection_poll(c,&target,&event);
    assert(a->surface && a->width==400 && a->height==300 && a->scale==(a->window==2?2u:1u));
}
static void connection_windows(void) {
    alive=1;full=0;source=42;queued=0;
    struct desk_connection c;struct desk_app a,b,*target;struct desk_packet event;
    desk_connection_init(&c);
    assert(!desk_window_open(&c,&a,"First",400,300));
    assert(desk_window_open(&c,&b,"Second",400,300)<0); /* One creation credit. */
    full=1;assert(!desk_connection_poll(&c,&target,&event) && !a.open_sent);
    full=0;assert(!desk_connection_poll(&c,&target,&event) && a.open_sent && last_sent.window==1);
    receive(DESK_OPEN_REPLY,0);assert(connection_receive(&c,&target,&event)==1 && target==&a && !a.opening);
    connection_configure(&c,&a);a.pixels[0]=0x123456;assert(desk_app_present(&a)==1);
    assert(desk_app_poll(&a,&event)<0); /* A second queue reader is forbidden. */
    assert(!desk_window_open(&c,&b,"Second",400,300));
    for(int n=0;n<8 && !b.open_sent;n++)desk_connection_poll(&c,&target,&event);
    assert(b.open_sent && b.window==2);
    /* No pre-admission service traffic. */
    int sent_before=sends;b.menu_pending=1;desk_app_menu_tick(&b);
    assert(sends==sent_before && b.menu_pending && desk_app_title(&b,"Early")<0);b.menu_pending=0;
    receive(DESK_OPEN_REPLY,0);incoming.window=2;assert(connection_receive(&c,&target,&event)==1 && target==&b);
    connection_configure(&c,&b);b.pixels[0]=0xabcdef;assert(desk_app_present(&b)==1 && last_sent.value==2 && blit_w==800 && blit_h==600);
    receive(DESK_RELEASE,1);incoming.window=2;incoming.surface=a.surface;incoming.serial=a.pending;
    assert(connection_receive(&c,&target,&event)==2 && a.pending && b.pending);
    receive(DESK_RELEASE,1);incoming.window=2;incoming.surface=b.surface;incoming.serial=b.pending;
    assert(connection_receive(&c,&target,&event)==2 && !b.pending && a.pending);
    /* Each admitted window accepts only its own valid authoritative snapshot. */
    struct desk_preferences appearance=desk_preferences_default();appearance.theme_accent=2;appearance.glass_level=2;
    a.dirty=b.dirty=0;receive(DESK_PREFERENCES,0);incoming.window=2;incoming.value=DESK_PREF_SAVED;
    memcpy(incoming.text,&appearance,sizeof(appearance));
    assert(connection_receive(&c,&target,&event)==1 && target==&b && b.preferences_valid && b.dirty && !a.preferences_valid && !a.dirty);
    b.dirty=0;appearance.theme_accent=3;receive(DESK_PREFERENCES,0);incoming.window=2;incoming.value=DESK_PREF_SAVED;
    memcpy(incoming.text,&appearance,sizeof(appearance));
    assert(connection_receive(&c,&target,&event)==2 && b.preferences.theme_accent==2 && !b.dirty);
    appearance.theme_accent=1;receive(DESK_PREFERENCES,0);incoming.window=1;incoming.value=DESK_PREF_SAVING;
    memcpy(incoming.text,&appearance,sizeof(appearance));
    assert(connection_receive(&c,&target,&event)==1 && target==&a && a.dirty && a.preferences.theme_accent==1 && b.preferences.theme_accent==2);
    /* A style-only snapshot redraws each window without replacing its canvas or state. */
    appearance.theme_accent=2;appearance.theme_style=1;b.dirty=0;
    uint32_t *b_pixels=b.pixels;uint64_t b_surface=b.surface;
    receive(DESK_PREFERENCES,0);incoming.window=2;incoming.value=DESK_PREF_SAVED;
    memcpy(incoming.text,&appearance,sizeof(appearance));
    assert(connection_receive(&c,&target,&event)==1 && target==&b && b.dirty && b.preferences.theme_style==1);
    assert(b.pixels==b_pixels && b.surface==b_surface && b.pixels[0]==0xabcdef);
    b.dirty=0;appearance.theme_style=3;
    receive(DESK_PREFERENCES,0);incoming.window=2;incoming.value=DESK_PREF_SAVED;
    memcpy(incoming.text,&appearance,sizeof(appearance));
    assert(connection_receive(&c,&target,&event)==2 && !b.dirty && b.preferences.theme_style==1);
    appearance=a.preferences;appearance.theme_style=2;a.dirty=0;
    receive(DESK_PREFERENCES,0);incoming.window=1;incoming.value=DESK_PREF_SAVED;
    memcpy(incoming.text,&appearance,sizeof(appearance));
    assert(connection_receive(&c,&target,&event)==1 && target==&a && a.dirty && a.preferences.theme_style==2 && a.pixels[0]==0x123456);
    receive(DESK_FOCUS,0);incoming.window=2;incoming.value=1;
    assert(connection_receive(&c,&target,&event)==1 && target==&b && b.focused && !a.focused);
    int checks_before=liveness_checks;
    source=99;receive(DESK_CLOSE,0);incoming.window=2;
    assert(connection_receive(&c,&target,&event)==2 && !b.closing && checks_before==liveness_checks);source=42;
    desk_window_close(&a);assert(desk_window_dispose(&a)<0 && desk_app_present(&a)<0);
    full=1;for(int n=0;n<3;n++)desk_connection_poll(&c,&target,&event);assert(!a.close_sent);
    full=0;for(int n=0;n<3;n++)desk_connection_poll(&c,&target,&event);assert(a.close_sent);
    receive(DESK_RELEASE,1);incoming.surface=a.surface;incoming.serial=a.pending;
    assert(connection_receive(&c,&target,&event)==2 && !a.pending && desk_window_dispose(&a)<0);
    receive(DESK_CLOSE_ACK,0);assert(connection_receive(&c,&target,&event)==1 && target==&a && a.closed);
    uint32_t *canvas=a.pixels;size_t canvas_bytes=(size_t)a.width*a.height*4;int old_destroyed=destroyed;
    assert(desk_window_dispose_with(&a,take_canvas,&taken_canvas)==-1 && a.pixels==canvas && a.connection==&c && !a.surface && destroyed==old_destroyed+1);
    refuse_canvas=0;
    assert(!desk_window_dispose_with(&a,take_canvas,&taken_canvas) && !a.pixels && !a.connection && taken_canvas==canvas && taken_bytes==canvas_bytes && destroyed==old_destroyed+1);
    assert(b.pixels[0]==0xabcdef && !b.closed && !b.failed);free(taken_canvas);taken_canvas=NULL;
    assert(!desk_window_open(&c,&a,"Refused",400,300) && a.window==3);
    for(int n=0;n<3;n++)desk_connection_poll(&c,&target,&event);
    receive(DESK_OPEN_REPLY,0);incoming.window=3;incoming.value=DESK_OPEN_CAPACITY;
    assert(connection_receive(&c,&target,&event)==1 && a.closed && a.open_result==DESK_OPEN_CAPACITY);
    assert(!desk_window_dispose(&a) && !b.closed);
    assert(!desk_window_open(&c,&a,"Reused storage",400,300) && a.window==4);
    for(int n=0;n<3;n++)desk_connection_poll(&c,&target,&event);
    receive(DESK_OPEN_REPLY,0);incoming.window=4;assert(connection_receive(&c,&target,&event)==1);
    connection_configure(&c,&a);
    receive(DESK_CLOSE,0);incoming.window=3;assert(connection_receive(&c,&target,&event)==2 && !a.closing);
    desk_window_close(&a);
    for(int n=0;n<3;n++)desk_connection_poll(&c,&target,&event);
    receive(DESK_CLOSE_ACK,0);incoming.window=4;assert(connection_receive(&c,&target,&event)==1);
    assert(!desk_window_dispose(&a));
    assert(!desk_window_open(&c,&a,"No canvas",400,300) && a.window==5);
    for(int n=0;n<3;n++)desk_connection_poll(&c,&target,&event);
    receive(DESK_OPEN_REPLY,0);incoming.window=5;assert(connection_receive(&c,&target,&event)==1);
    receive(DESK_CONFIGURE,1);incoming.window=5;incoming.width=400;incoming.height=300;
    assert(connection_receive(&c,&target,&event)==2);pixel_failure=1;
    for(int n=0;n<3 && !a.closing;n++)desk_connection_poll(&c,&target,&event);
    pixel_failure=0;assert(a.closing && a.failed && !c.failed && event.type==DESK_WINDOW_FAILED && !b.closed);
    for(int n=0;n<3;n++)desk_connection_poll(&c,&target,&event);
    receive(DESK_CLOSE_ACK,0);incoming.window=5;assert(connection_receive(&c,&target,&event)==1);
    assert(!desk_window_dispose(&a));
    assert(!desk_window_open(&c,&a,"Final",400,300) && a.window==6);
    for(int n=0;n<3;n++)desk_connection_poll(&c,&target,&event);
    receive(DESK_OPEN_REPLY,0);incoming.window=6;assert(connection_receive(&c,&target,&event)==1);
    connection_configure(&c,&a);
    assert(desk_app_present(&a)==1);
    ticks+=625;c.cursor=&a;
    struct desk_connection stale=c;
    receive(DESK_RELEASE,a.pending_generation);incoming.window=a.window;
    incoming.surface=a.surface;incoming.serial=a.pending-1;
    assert(desk_connection_poll(&stale,&target,&event)<0 && stale.failed && a.pending);
    receive(DESK_RELEASE,a.pending_generation);incoming.window=a.window;
    incoming.surface=a.surface;incoming.serial=a.pending;
    assert(desk_connection_poll(&c,&target,&event)==2 && !a.pending && !c.failed);
    a.dirty=1;assert(desk_app_present(&a)==1);b.dirty=1;assert(desk_app_present(&b)==1);
    alive=0;assert(desk_connection_poll(&c,&target,&event)<0 && c.disconnected && !a.pending && !b.pending);
    assert(!desk_window_dispose(&a) && !desk_window_dispose(&b) && !c.windows);alive=1;
    desk_connection_init(&c);assert(!desk_window_open(&c,&a,"Timeout",400,300));
    assert(!desk_connection_poll(&c,&target,&event));ticks+=501;
    receive(DESK_KEY,0);incoming.window=99;
    assert(desk_connection_poll(&c,&target,&event)<0 && c.failed);queued=0;
    puts("desk-connection: PASS two windows, single reader, creation credit/refusal, independent focus/frames, blocked close, stale IDs, server death and flood deadline");
}
_Static_assert(sizeof(struct desk_preferences)<=sizeof(((struct desk_packet *)0)->text), "preferences snapshot fits packet");
static void parent_dialogs(void) {
    alive=1;full=0;source=42;queued=0;
    struct desk_connection c,foreign;struct desk_app parent,other,*target;struct desk_packet event;
    struct desk_dialog_window dialog={0};
    desk_connection_init(&c);desk_connection_init(&foreign);
    assert(!desk_window_open(&c,&parent,"Document",400,300));
    desk_connection_poll(&c,&target,&event);
    receive(DESK_OPEN_REPLY,0);assert(connection_receive(&c,&target,&event)==1);
    assert(desk_window_open_dialog(&foreign,&other,&parent,"Foreign",400,300)<0);
    assert(!desk_dialog_window_sync(&dialog,&parent,1,"Save",400,300));
    assert(dialog.window.parent_window==parent.window);
    assert(dialog.window.open_request.value==(DESK_OPEN_CONNECTION|DESK_OPEN_MODAL));
    assert(dialog.window.open_request.generation==parent.window);
    for(int n=0;n<8 && !dialog.window.open_sent;n++)desk_connection_poll(&c,&target,&event);
    receive(DESK_OPEN_REPLY,0);incoming.window=dialog.window.window;
    assert(connection_receive(&c,&target,&event)==1);
    /* Admission may precede asynchronous compositor allocation. Do not lay
     * out a dialog at zero dimensions and lose its initial keyboard focus. */
    assert(!desk_dialog_window_sync(&dialog,&parent,1,"Save",400,300));
    connection_configure(&c,&dialog.window);
    assert(desk_dialog_window_sync(&dialog,&parent,1,"Save",400,300)==1);
    struct desk_preferences prefs=desk_preferences_default();
    receive(DESK_PREFERENCES,0);incoming.window=dialog.window.window;incoming.value=DESK_PREF_SAVED;
    memcpy(incoming.text,&prefs,sizeof(prefs));assert(connection_receive(&c,&target,&event)==1);
    dialog.window.dirty=0;dialog.window.pixels[0]=0x1234;prefs.theme_style=2;
    receive(DESK_PREFERENCES,0);incoming.window=dialog.window.window;incoming.value=DESK_PREF_SAVED;
    memcpy(incoming.text,&prefs,sizeof(prefs));
    assert(connection_receive(&c,&target,&event)==1 && target==&dialog.window && dialog.window.dirty && dialog.window.pixels[0]==0x1234);
    assert(dialog.window.parent_window==parent.window && !strcmp(dialog.title,"Save"));
    full=1;assert(desk_dialog_window_sync(&dialog,&parent,1,"Open",400,300)==1 && !strcmp(dialog.title,"Save"));
    full=0;assert(desk_dialog_window_sync(&dialog,&parent,1,"Open",400,300)==1 && !strcmp(dialog.title,"Open"));
    assert(last_sent.type==DESK_TITLE && last_sent.window==dialog.window.window);
    assert(desk_window_open_dialog(&c,&other,&parent,"Duplicate",400,300)<0);
    assert(desk_window_open_dialog(&c,&other,&dialog.window,"Nested",400,300)<0);
    desk_window_close(&parent);assert(parent.closing && dialog.window.closing);
    for(int n=0;n<8;n++)desk_connection_poll(&c,&target,&event);
    assert(dialog.window.close_sent && !parent.close_sent);
    receive(DESK_CLOSE_ACK,0);incoming.window=dialog.window.window;
    assert(connection_receive(&c,&target,&event)==1);
    for(int n=0;n<8 && !parent.close_sent;n++)desk_connection_poll(&c,&target,&event);
    assert(parent.close_sent);
    receive(DESK_CLOSE_ACK,0);incoming.window=parent.window;
    assert(connection_receive(&c,&target,&event)==1 && parent.closed);
    assert(desk_window_dispose(&parent)<0); /* Caller must retire child storage first. */
    assert(!desk_dialog_window_sync(&dialog,&parent,0,"Save",400,300));
    assert(!dialog.window.connection && !desk_window_dispose(&parent));
    puts("desk-dialog: PASS same-owner admission, no nesting/duplicate, child-before-parent close/disposal");
}
static void application_lifecycle(void) {
    struct desk_application_lifecycle a={0};
    assert(!desk_application_close_next(&a,1));desk_application_quit(&a);
    assert(desk_application_close_next(&a,1) && !desk_application_close_next(&a,2));
    desk_application_cancel_quit(&a,2);assert(a.quitting && a.closing_window==1);
    desk_application_closed(&a,1);assert(desk_application_close_next(&a,2));
    desk_application_cancel_quit(&a,2);assert(!a.quitting && !a.closing_window);
    struct desk_open_document r={0};struct desk_packet p=desk_packet_new(DESK_OPEN_DOCUMENT);
    struct desk_file_identity identity={UINT64_MAX,UINT64_C(0xfedcba9887654321)};
    desk_handoff_set(&p,identity);
    p.window=7;p.input_serial=10;p.height=88;memset(p.text,'x',88);p.text[0]='/';
    assert(!desk_open_document_receive(&r,&p));
    p.serial=88;p.height=42;p.width=1;memset(p.text,'y',41);p.text[41]=0;
    assert(desk_open_document_receive(&r,&p)==1 && r.ready && strlen(r.path)==129);
    assert(desk_identity_equal(r.identity,identity));
    struct desk_packet newer=p;newer.serial=0;newer.input_serial=11;
    assert(!desk_open_document_receive(&r,&newer) && r.request==10);
    desk_open_document_finish(&r,1);assert(r.reply_pending && r.reply.window==7 && r.reply.serial==10 && !r.reply.value);
    full=1;desk_open_document_tick(&r,42);assert(r.reply_pending);
    full=0;desk_open_document_tick(&r,42);assert(!r.reply_pending && last_sent.type==DESK_OPEN_DOCUMENT_REPLY);
    p.serial=0;p.input_serial=10;assert(!desk_open_document_receive(&r,&p)); /* Replay. */
    p.input_serial=11;p.height=4;memcpy(p.text,"bad",4);
    assert(desk_open_document_receive(&r,&p)==-1 && r.reply_pending && r.reply.value==1);
    desk_open_document_tick(&r,42);p.input_serial=12;p.height=3;p.width=0;memcpy(p.text,"/ab",3);
    assert(!desk_open_document_receive(&r,&p));p.serial=99;
    assert(desk_open_document_receive(&r,&p)==-1 && r.reply_pending);
    desk_open_document_tick(&r,42);
    p.input_serial=13;p.serial=0;p.width=0;
    assert(!desk_open_document_receive(&r,&p));
    p.serial=3;p.height=1;p.width=1;p.text[0]=0;p.generation--;
    assert(desk_open_document_receive(&r,&p)==-1 && r.reply_pending && !r.ready);
    desk_open_document_tick(&r,42);
    p.input_serial=14;p.serial=0;p.generation=0;
    assert(desk_open_document_receive(&r,&p)==-1 && !r.ready);
    puts("desk-application: PASS sequential quit/cancel, owned path chunks, stale rejection, refusal and acknowledgement retry");
}
static void reserved_first_canvas(void) {
    /* A post-helper allocation cannot enter the sole-main private map path.
     * Refuse that allocation in the real configure handler, then show the
     * adopted path needs no allocator while surface creation stays required. */
    struct desk_connection c;struct desk_app a,*target;struct desk_packet event;
    desk_connection_init(&c);full=0;source=42;queued=0;alive=1;
    assert(!desk_window_open(&c,&a,"No reservation",400,300));
    receive(DESK_OPEN_REPLY,0);incoming.window=a.window;connection_receive(&c,&target,&event);
    pixel_failure=1;receive(DESK_CONFIGURE,1);incoming.window=a.window;incoming.width=400;incoming.height=300;
    connection_receive(&c,&target,&event);
    for(unsigned i=0;i<8 && !a.failed;i++)desk_connection_poll(&c,&target,&event);
    assert(a.failed && !a.pixels && !a.surface);pixel_failure=0;
    for(unsigned mismatch=0;mismatch<2;mismatch++) {
        desk_connection_init(&c);assert(!desk_window_open(&c,&a,"Reserved",400,300));
        uint32_t *pixels=desk_pixels_alloc(400,300);assert(pixels);pixels[0]=123;
        assert(desk_app_adopt_pixels(&a,pixels,0,300)<0 && !a.pixels);
        assert(!desk_app_adopt_pixels(&a,pixels,400,300));
        assert(desk_app_adopt_pixels(&a,pixels,400,300)<0);
        unsigned allocs=pixel_allocs,frees=pixel_frees;
        receive(DESK_OPEN_REPLY,0);incoming.window=a.window;connection_receive(&c,&target,&event);
        if(!mismatch)pixel_failure=1;
        receive(DESK_CONFIGURE,1);incoming.window=a.window;incoming.width=mismatch?500:400;incoming.height=300;
        connection_receive(&c,&target,&event);
        for(unsigned i=0;i<8 && !a.surface;i++)desk_connection_poll(&c,&target,&event);
        assert(a.surface && !a.failed);
        assert(pixel_allocs==allocs+mismatch && pixel_frees==frees+mismatch);
        if(!mismatch)assert(a.pixels==pixels && pixels[0]==123);
        pixel_failure=0;
        assert(desk_app_adopt_pixels(&a,a.pixels,a.width,a.height)<0);
        a.closed=1;assert(!desk_window_dispose(&a));assert(pixel_frees==frees+mismatch+1);
    }
    /* Closing before CONFIGURE still owns and frees the adopted mapping once. */
    desk_connection_init(&c);assert(!desk_window_open(&c,&a,"Early close",400,300));
    uint32_t *early=desk_pixels_alloc(400,300);assert(!desk_app_adopt_pixels(&a,early,400,300));
    unsigned early_frees=pixel_frees;a.opening=0;a.closed=1;
    assert(!desk_window_dispose(&a) && pixel_frees==early_frees+1);
    desk_connection_init(&c);assert(!desk_window_open(&c,&a,"Surface failure",400,300));
    uint32_t *pixels=desk_pixels_alloc(400,300);assert(!desk_app_adopt_pixels(&a,pixels,400,300));
    unsigned frees=pixel_frees;surface_failure=1;
    receive(DESK_OPEN_REPLY,0);incoming.window=a.window;connection_receive(&c,&target,&event);
    receive(DESK_CONFIGURE,1);incoming.window=a.window;incoming.width=400;incoming.height=300;
    connection_receive(&c,&target,&event);
    for(unsigned i=0;i<8 && !a.failed;i++)desk_connection_poll(&c,&target,&event);
    assert(a.failed && a.pixels==pixels && pixel_frees==frees);
    surface_failure=0;a.closed=1;assert(!desk_window_dispose(&a));assert(pixel_frees==frees+1);
}
int main(void) {
    struct desk_app stable={.server=42,.surface=1,.generation=7,.configure={.generation=7}};
    assert(desk_app_wait(&stable,10)==0 && waits==1);
    wait_result=1;assert(desk_app_wait(&stable,10)==1 && waits==2);
    wait_result=-1;assert(desk_app_wait(&stable,10)==-1 && waits==3);
    assert(desk_app_wait(NULL,10)==-1 && desk_app_wait(&stable,101)==-1);
    struct desk_app blocked=stable;
#define REFUSE(field,value) do { blocked=stable;blocked.field=value;assert(desk_app_wait(&blocked,10)==-1 && waits==3); } while(0)
    REFUSE(server,0);REFUSE(surface,0);REFUSE(generation,8);REFUSE(closed,1);REFUSE(failed,1);
    REFUSE(dirty,1);REFUSE(pending,1);REFUSE(send_since,1);REFUSE(menu_pending,1);
#undef REFUSE
    struct srv_gui_wait watch={.deadline_us=54321,.count=1,.fds={{.fd=7,.events=SRV_POLLIN}}};
    assert(desk_app_wait_io(&stable,&watch)==(SRV_GUI_CANCELED|SRV_GUI_FD_READY) && stable.wait_epoch==1 && io_waits==1);
    assert(desk_app_wait_io(&stable,&watch)>0 && stable.wait_epoch==2);
    blocked=stable;blocked.dirty=1;assert(desk_app_wait_io(&blocked,&watch)<0 && io_waits==2);
    struct desk_connection quiet={.server=42,.windows=&stable,.wait_epoch=2};stable.connection=&quiet;
    assert(desk_app_wait_io(&stable,&watch)<0 && desk_connection_wait_io(&quiet,&watch)>0 && quiet.wait_epoch==3);
    stable.pending=1;assert(desk_connection_wait_io(&quiet,&watch)<0 && io_waits==3);
    struct desk_app a;struct desk_packet event;struct desk_canvas canvas;
    assert(!desk_app_open(&a,"Test",400,300));assert(last_sent.type==DESK_OPEN);
    assert(!desk_app_canvas(&a,&canvas));
    receive(DESK_CONFIGURE,1);incoming.width=400;incoming.height=300;incoming.window=2;
    assert(desk_app_poll(&a,&event)==2 && !a.server && !a.configure.generation);
    receive(DESK_CONFIGURE,1);incoming.width=400;incoming.height=300;
    assert(desk_app_poll(&a,&event)==2 && a.server==42);
    assert(desk_app_poll(&a,&event)==1 && event.type==DESK_CONFIGURE && created==1);
    assert(desk_app_canvas(&a,&canvas)==1 && canvas.width==400);
    full=1;assert(!desk_app_present(&a) && a.dirty && !a.pending);
    full=0;assert(desk_app_present(&a)==1 && a.pending==1 && !a.dirty);
    receive(DESK_CONFIGURE,2);incoming.width=500;incoming.height=350;
    assert(desk_app_poll(&a,&event)==2 && created==1 && !destroyed);
    receive(DESK_POINTER,1);assert(desk_app_poll(&a,&event)==2);
    receive(DESK_CONTEXT,1);assert(desk_app_poll(&a,&event)==2);
    receive(DESK_RELEASE,1);incoming.surface=a.surface;incoming.serial=999;
    desk_app_poll(&a,&event);assert(a.pending==1);
    receive(DESK_RELEASE,1);incoming.surface=a.surface;incoming.serial=1;incoming.window=2;
    assert(desk_app_poll(&a,&event)==2 && a.pending==1);
    receive(DESK_CLOSE,1);incoming.window=2;assert(desk_app_poll(&a,&event)==2 && !a.closed);
    receive(DESK_RELEASE,1);incoming.surface=a.surface;incoming.serial=1;
    assert(desk_app_poll(&a,&event)==2 && !a.pending);
    assert(desk_app_poll(&a,&event)==1 && a.width==500 && created==2 && destroyed==1);
    receive(DESK_CONTEXT,1);assert(desk_app_poll(&a,&event)==2);
    receive(DESK_CONTEXT,2);assert(desk_app_poll(&a,&event)==1 && event.type==DESK_CONTEXT);
    receive(DESK_KEY,2);incoming.input_serial=17;
    assert(desk_app_poll(&a,&event)==1 && a.input_serial==17 && a.dirty);
    assert(desk_app_present(&a)==1 && last_sent.input_serial==17);
    receive(DESK_FOCUS,2);incoming.value=0;assert(desk_app_poll(&a,&event)==1 && !a.focused);
    receive(DESK_RELEASE,2);incoming.surface=a.surface;incoming.serial=2;desk_app_poll(&a,&event);
    assert(!desk_app_title(&a,"Changed") && last_sent.type==DESK_TITLE);
    assert(!desk_app_launch(&a,DESK_APP_TEXT,"/fat/document.txt") && last_sent.type==DESK_LAUNCH && last_sent.width==1);
    char path[160];memset(path,'a',159);path[0]='/';path[159]=0;
    int before=sends;assert(!desk_app_launch(&a,DESK_APP_TEXT,path) && sends==before+2 && last_sent.serial==88);
    assert(desk_app_launch(&a,99,path)<0);
    struct desk_file_identity input={17,UINT64_MAX};
    assert(!desk_app_launch_file(&a,DESK_APP_TEXT,path,input) && desk_identity_equal(desk_handoff_get(&last_sent),input));
    assert(!desk_app_open_selection(&a,path,1,input) && desk_identity_equal(desk_handoff_get(&last_sent),input));
    assert(!desk_app_drop_selection(&a,path,7,input) && desk_identity_equal(desk_handoff_get(&last_sent),input));
    assert(!desk_app_open_document(&a,path,1) && !desk_handoff_get(&last_sent).device && !desk_handoff_get(&last_sent).inode);
    assert(!desk_app_drop_document(&a,path,7) && !desk_handoff_get(&last_sent).device && !desk_handoff_get(&last_sent).inode);
    input.device=0;assert(desk_app_launch_file(&a,DESK_APP_TEXT,path,input)<0);
    receive(DESK_CLOSE_REQUEST,2);assert(desk_app_poll(&a,&event)==1 && !a.closed);
    assert(!desk_app_cancel_close(&a) && last_sent.type==DESK_CANCEL_CLOSE);
    struct desk_menu_item menu[]={ {0,DESK_MENU_HEADING,"File",""},{1,0,"New","Ctrl-N"},{2,DESK_MENU_DISABLED,"Save","Ctrl-S"} };
    assert(!desk_app_menus(&a,menu,3));uint64_t revision=a.menu_revision;
    full=1;desk_app_menu_tick(&a);assert(a.menu_pending && !a.menu_next);
    full=0;before=sends;desk_app_menu_tick(&a);assert(!a.menu_pending && sends==before+3 && last_sent.value==1);
    assert(!desk_app_menus(&a,menu,3) && a.menu_revision==revision && !a.menu_pending);
    receive(DESK_MENU_ACTION,0);incoming.serial=revision;incoming.value=1;assert(desk_app_poll(&a,&event)==2); /* Unfocused. */
    a.focused=1;receive(DESK_MENU_ACTION,0);incoming.serial=revision;incoming.value=1;assert(desk_app_poll(&a,&event)==1);
    receive(DESK_MENU_ACTION,0);incoming.serial=revision;incoming.value=2;assert(desk_app_poll(&a,&event)==2);
    receive(DESK_MENU_ACTION,0);incoming.serial=revision-1;incoming.value=1;assert(desk_app_poll(&a,&event)==2);
    receive(DESK_MENU_ACTION,0);incoming.serial=revision;incoming.value=999;assert(desk_app_poll(&a,&event)==2);
    assert(!desk_app_menus(&a,NULL,0));desk_app_menu_tick(&a);assert(last_sent.type==DESK_MENU_SET && !last_sent.width && last_sent.value);
    alive=0;assert(desk_app_poll(&a,&event)<0 && a.closed);
    desk_app_close(&a);assert(destroyed==2 && !a.pixels);
    alive=1;assert(!desk_app_open(&a,"Timeout",400,300));ticks+=501;
    assert(desk_app_poll(&a,&event)<0 && a.failed);desk_app_close(&a);
    reserved_first_canvas();
    puts("first-canvas: PASS refused late allocation, adopted no-allocation configure, geometry fallback, duplicate/admission refusal, early close and surface-failure ownership");
    refused_resize();
    density_surfaces();
    connection_windows();
    parent_dialogs();
    application_lifecycle();
    puts("desk-app: PASS ownership, release-before-resize, stale input, retry, launch chunks, close veto, server loss and timeout");
}
