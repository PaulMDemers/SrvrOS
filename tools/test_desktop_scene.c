#include <assert.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include "../userspace/deskd/scene.h"
#include <srvros/desktop_protocol.h>
#include <srvros/desk_wallpaper_draw.h>

enum { W=640,H=480,S=647 };
static uint32_t full[S*H],tiles[S*H],front[310*260];
static uint32_t other_front[310*260];
static void wallpaper_layouts(void) {
    enum { FRAME_W=8,FRAME_H=6,STRIDE=18 };
    const struct desk_rect frame={0,0,FRAME_W,FRAME_H};
    const uint32_t image[]={0xff000001,0xff000002,0xff000003,0xff000004,
                            0xff000005,0xff000006,0xff000007,0xff000008};
    const struct { unsigned x,y,expected; } probes[DESK_WALLPAPER_LAYOUT_COUNT][4]={
        [DESK_WALLPAPER_FILL]={{2,0,2},{5,0,3},{2,5,6},{5,5,7}},
        [DESK_WALLPAPER_FIT]={{0,0,0},{0,1,1},{7,4,8},{7,5,0}},
        [DESK_WALLPAPER_STRETCH]={{0,0,1},{7,0,4},{0,5,5},{7,5,8}},
        [DESK_WALLPAPER_CENTER]={{1,2,0},{2,2,1},{5,3,8},{6,3,0}},
        [DESK_WALLPAPER_TILE]={{0,0,1},{4,0,1},{0,2,1},{7,5,8}},
    };
    const unsigned outputs[]={1,2,DESK_SCALE_125,DESK_SCALE_150,DESK_SCALE_175};
    for(unsigned i=0;i<sizeof(outputs)/sizeof(*outputs);i++) {
        unsigned scale=desk_scale_density(outputs[i]);
        for(unsigned layout=0;layout<DESK_WALLPAPER_LAYOUT_COUNT;layout++) {
            uint32_t all[STRIDE*FRAME_H*2]={0},partial[STRIDE*FRAME_H*2]={0};
            struct desk_canvas a,b;
            assert(!desk_canvas_init_scaled(&a,all,FRAME_W,FRAME_H,STRIDE,scale));
            assert(!desk_canvas_init_scaled(&b,partial,FRAME_W,FRAME_H,STRIDE,scale));
            desk_wallpaper_draw_layout(&a,frame,image,4,2,layout,outputs[i]);
            for(int y=0;y<FRAME_H;y+=2) for(int x=0;x<FRAME_W;x+=3) {
                desk_clip(&b,(struct desk_rect){x,y,3,2});
                desk_wallpaper_draw_layout(&b,frame,image,4,2,layout,outputs[i]);
            }
            assert(!memcmp(all,partial,sizeof(all)) && a.pixel_writes==b.pixel_writes);
            for(unsigned y=0;y<FRAME_H*scale;y++) for(unsigned x=FRAME_W*scale;x<STRIDE;x++)
                assert(!all[y*STRIDE+x]);
            if(outputs[i]==1) for(unsigned p=0;p<4;p++)
                assert(all[probes[layout][p].y*STRIDE+probes[layout][p].x]==probes[layout][p].expected);
            if(outputs[i]==2 && layout==DESK_WALLPAPER_CENTER)
                assert(!all[5*STRIDE+5] && all[5*STRIDE+6]==1 && all[6*STRIDE+9]==8 && !all[6*STRIDE+10]);
            if(outputs[i]==DESK_SCALE_150 && layout==DESK_WALLPAPER_TILE)
                assert(all[4]==4 && all[6]==1 && all[7]==2);
        }
    }
    uint32_t cropped[STRIDE*FRAME_H]={0};struct desk_canvas canvas;
    assert(!desk_canvas_init(&canvas,cropped,FRAME_W,FRAME_H,STRIDE));
    desk_wallpaper_draw_layout(&canvas,frame,image,2,4,DESK_WALLPAPER_FIT,1);
    assert(!cropped[1] && cropped[2]==1 && cropped[5*STRIDE+4]==8 && !cropped[5*STRIDE+5]);
    memset(cropped,0,sizeof(cropped));
    desk_wallpaper_draw_layout(&canvas,(struct desk_rect){1,1,2,2},image,4,2,DESK_WALLPAPER_CENTER,1);
    assert(!cropped[STRIDE] && cropped[STRIDE+1]==2 && cropped[STRIDE+2]==3 && !cropped[STRIDE+3]);
    puts("desktop-wallpaper-layout: PASS five modes, crop and margins, clipped redraw, density and tile phase");
}
static struct desk_rect paint_bounds(struct desk_rect frame) {
    frame.w+=6;frame.h+=8;return frame;
}
static void draw_damage(struct desk_canvas *canvas,const struct desktop_scene *scene,struct desk_damage *damage) {
    int order[DESKD_WINDOWS];desktop_stack(scene,order);
    for(unsigned i=0;i<damage->count;i++) {
        desk_clip(canvas,damage->rects[i]);desktop_draw_ordered(canvas,scene,order,1);
    }
}
static void dynamic_damage(void) {
    for(unsigned style=0;style<3;style++) for(unsigned glass=0;glass<3;glass++) {
        for(unsigned i=0;i<310*260;i++) { front[i]=(i*37u)&0xffffff;other_front[i]=(i*139u)&0xffffff; }
        struct desktop_scene s={.focus=1,.cursor_x=500,.cursor_y=450};
        assert(!desk_theme_configure_style(&s.theme,style,0,glass,16));
        s.windows[0]=(struct desktop_window){.frame={35,55,312,305},.pixels=front,
            .width=310,.height=260,.visible=1,.title="Lower"};
        s.windows[1]=(struct desktop_window){.frame={145,115,302,305},.pixels=other_front,
            .width=300,.height=260,.visible=1,.title="Foreground"};
        struct desk_canvas fresh,partial;
        assert(!desk_canvas_init(&fresh,full,W,H,S));assert(!desk_canvas_init(&partial,tiles,W,H,S));
        for(unsigned i=0;i<S*H;i++)full[i]=tiles[i]=0xdeadbeef;
        desktop_draw(&partial,&s);
        struct desk_damage damage;desk_damage_init(&damage,W,H);
        desk_damage_add(&damage,paint_bounds(s.windows[1].frame));
        s.windows[1].frame.x+=55;s.windows[1].frame.y-=25;
        desk_damage_add(&damage,paint_bounds(s.windows[1].frame));
        draw_damage(&partial,&s,&damage);desktop_draw(&fresh,&s);
        assert(!memcmp(full,tiles,sizeof(full)));
        desk_damage_init(&damage,1440,900);
        desktop_snap_damage(&damage,(struct desk_rect){8,52,1424,768});
        assert(damage.count==4);
        for(unsigned i=0;i<damage.count;i++)assert(damage.rects[i].w==48 && damage.rects[i].h==48);
        /* Redraw an unchanged translucent preview over changing content, then
         * switch and remove it. Each partial frame must equal a fresh frame. */
        s.snap_preview=DESKTOP_TILE_LEFT;s.snap_frame=(struct desk_rect){8,52,300,348};
        desk_damage_init(&damage,W,H);desktop_snap_damage(&damage,s.snap_frame);
        draw_damage(&partial,&s,&damage);desktop_draw(&fresh,&s);assert(!memcmp(full,tiles,sizeof(full)));
        for(unsigned i=0;i<310*260;i++)front[i]=(i*71u+33u)&0xffffff;
        desk_damage_init(&damage,W,H);desk_damage_add(&damage,paint_bounds(s.windows[0].frame));
        draw_damage(&partial,&s,&damage);desktop_draw(&fresh,&s);assert(!memcmp(full,tiles,sizeof(full)));
        desk_damage_init(&damage,W,H);desktop_snap_damage(&damage,s.snap_frame);
        s.snap_preview=DESKTOP_TILE_RIGHT;s.snap_frame=(struct desk_rect){332,52,300,348};desktop_snap_damage(&damage,s.snap_frame);
        draw_damage(&partial,&s,&damage);desktop_draw(&fresh,&s);assert(!memcmp(full,tiles,sizeof(full)));
        desk_damage_init(&damage,W,H);desktop_snap_damage(&damage,s.snap_frame);s.snap_preview=0;
        draw_damage(&partial,&s,&damage);desktop_draw(&fresh,&s);assert(!memcmp(full,tiles,sizeof(full)));
        /* Redraw the old and new footprints across cursor sizes and hotspots. */
        const int shapes[]={1,2,4,8,5,6,9,10,0,DESK_SHAPE_TEXT,DESK_SHAPE_LINK,
            DESK_SHAPE_CROSS,DESK_SHAPE_COPY,DESK_SHAPE_MOVE,DESK_SHAPE_FORBIDDEN};
        for(unsigned k=0;k<sizeof(shapes)/sizeof(shapes[0]);k++) {
            desk_damage_init(&damage,W,H);
            desk_damage_add(&damage,desktop_cursor_bounds(&s));
            s.cursor_shape=shapes[k];s.cursor_scale=DESK_CURSOR_SCALE_MIN+k%5*DESK_CURSOR_SCALE_STEP;
            if(k==7) { s.cursor_x=W-2;s.cursor_y=H-2; }
            desk_damage_add(&damage,desktop_cursor_bounds(&s));
            draw_damage(&partial,&s,&damage);desktop_draw(&fresh,&s);
            assert(!memcmp(full,tiles,sizeof(full)));
        }
        uint32_t image[]={0xffff00ee,0x80102040,0,0xff102030,0xff000000,0xff112233};
        struct desktop_bitmap bitmap={image,-2,-1,3,2};
        for(int k=0;k<3;k++) {
            desk_damage_init(&damage,W,H);
            desk_damage_add(&damage,desktop_cursor_bounds(&s));
            s.pointer_image=k==2?NULL:&bitmap;
            s.cursor_shape=k==0?DESK_SHAPE_BITMAP:k==1?DESK_SHAPE_COPY:DESK_SHAPE_HIDDEN;
            s.cursor_x=k==0?150:1;s.cursor_y=k==0?125:0;
            desk_damage_add(&damage,desktop_cursor_bounds(&s));
            draw_damage(&partial,&s,&damage);desktop_draw(&fresh,&s);
            if(!k)assert(full[124*S+148]==0xff00ee);
            assert(!memcmp(full,tiles,sizeof(full)));
        }
        s.cursor_shape=0;
        for(unsigned icon=0;icon<DESK_CURSOR_ICON_COUNT;icon++) {
            desk_damage_init(&damage,W,H);
            desk_damage_add(&damage,desktop_cursor_bounds(&s));
            s.cursor_icon=icon;s.cursor_scale=DESK_CURSOR_SCALE_MAX;s.cursor_x=500;s.cursor_y=410;
            desk_damage_add(&damage,desktop_cursor_bounds(&s));
            draw_damage(&partial,&s,&damage);desktop_draw(&fresh,&s);
            assert(!memcmp(full,tiles,sizeof(full)));
        }
        /* Replace the lower window's cached pixels while foreground glass
         * overlaps it, as when the application scrolls and commits a frame. */
        for(unsigned i=0;i<310*260;i++)front[i]=(i*101u+0x123456u)&0xffffff;
        desk_damage_init(&damage,W,H);desk_damage_add(&damage,paint_bounds(s.windows[0].frame));
        draw_damage(&partial,&s,&damage);desktop_draw(&fresh,&s);
        assert(!memcmp(full,tiles,sizeof(full)));
    }
}
/* Physical-stride scene composition must remain identical for clipped redraws
 * while cached client frames independently transition between 1x and 2x. */
static void native_density_scene(void) {
    enum { PS=W*2+11, PH=H*2, GUARD=19, FW=320, FH=240 };
    const size_t count=(size_t)PS*PH, source_count=(size_t)FW*FH*4;
    uint32_t *a=malloc((count+2*GUARD)*sizeof(*a)),*b=malloc((count+2*GUARD)*sizeof(*b));
    uint32_t *source_a=malloc((source_count+2*GUARD)*sizeof(*source_a));
    uint32_t *source_b=malloc((source_count+2*GUARD)*sizeof(*source_b));
    assert(a && b && source_a && source_b);
    for(size_t i=0;i<source_count+2*GUARD;i++)source_a[i]=source_b[i]=0xdeadbeef;
    for(size_t i=0;i<source_count;i++) {
        source_a[GUARD+i]=(uint32_t)(0x100000u | ((i*37u)&0x0fffffu));
        source_b[GUARD+i]=(uint32_t)(0x800000u | ((i*91u)&0x0fffffu));
    }
    for(unsigned style=0;style<3;style++)for(unsigned mixed=0;mixed<3;mixed++) {
        unsigned lower_scale=mixed==1?1:2,upper_scale=mixed==2?1:2;
        struct desktop_scene s={.focus=1,.cursor_x=600,.cursor_y=450,.cursor_shape=5,
            .snap_preview=DESKTOP_TILE_RIGHT,.snap_frame={330,52,300,348}};
        assert(!desk_theme_configure_style(&s.theme,style,1,2,16));
        s.windows[0]=(struct desktop_window){.frame={20,60,322,285},.pixels=source_a+GUARD,
            .width=FW,.height=FH,.scale=lower_scale,.visible=1,.title="Lower"};
        s.windows[1]=(struct desktop_window){.frame={200,160,322,285},.pixels=source_b+GUARD,
            .width=FW,.height=FH,.scale=upper_scale,.visible=1,.title="Upper"};
        for(size_t i=0;i<count+2*GUARD;i++)a[i]=b[i]=0xdeadbeef;
        struct desk_canvas full2,tiled2;
        assert(!desk_canvas_init_scaled(&full2,a+GUARD,W,H,PS,2));
        assert(!desk_canvas_init_scaled(&tiled2,b+GUARD,W,H,PS,2));
        desk_clip(&full2,(struct desk_rect){0,0,W,H});desktop_draw(&full2,&s);
        for(int y=0;y<H;y+=29)for(int x=0;x<W;x+=31) {
            desk_clip(&tiled2,(struct desk_rect){x,y,31,29});desktop_draw(&tiled2,&s);
        }
        assert(!memcmp(a,b,(count+2*GUARD)*sizeof(*a)));
        /* Two unoccluded samples verify native source pixels and nearest 1x
         * expansion, rather than merely comparing two identical draw paths. */
        for(unsigned dy=0;dy<2;dy++)for(unsigned dx=0;dx<2;dx++) {
            unsigned lx=50,ly=120,ux=250,uy=220;
            size_t li=((ly-104)*lower_scale+dy*lower_scale/2)*(FW*lower_scale)+(lx-21)*lower_scale+dx*lower_scale/2;
            size_t ui=((uy-204)*upper_scale+dy*upper_scale/2)*(FW*upper_scale)+(ux-201)*upper_scale+dx*upper_scale/2;
            assert(a[GUARD+(ly*2+dy)*PS+lx*2+dx]==source_a[GUARD+li]);
            assert(a[GUARD+(uy*2+dy)*PS+ux*2+dx]==source_b[GUARD+ui]);
        }
        for(size_t i=0;i<GUARD;i++) {
            assert(a[i]==0xdeadbeef && a[GUARD+count+i]==0xdeadbeef);
            assert(source_a[i]==0xdeadbeef && source_a[GUARD+source_count+i]==0xdeadbeef);
            assert(source_b[i]==0xdeadbeef && source_b[GUARD+source_count+i]==0xdeadbeef);
        }
        for(int y=0;y<PH;y++)for(int x=W*2;x<PS;x++)assert(a[GUARD+(size_t)y*PS+x]==0xdeadbeef);
        assert(full2.pixel_writes && full2.pixel_writes<(uint64_t)W*H*4*100);
        assert(tiled2.pixel_writes && tiled2.pixel_writes<(uint64_t)W*H*4*100);
        struct desk_damage damage;desk_damage_init(&damage,W,H);
        desk_damage_add(&damage,paint_bounds(s.windows[1].frame));
        s.windows[1].frame.x-=43;s.windows[1].frame.y-=21;
        desk_damage_add(&damage,paint_bounds(s.windows[1].frame));
        draw_damage(&tiled2,&s,&damage);
        desk_clip(&full2,(struct desk_rect){0,0,W,H});desktop_draw(&full2,&s);
        assert(!memcmp(a,b,(count+2*GUARD)*sizeof(*a)));
        int order[DESKD_WINDOWS];desktop_stack(&s,order);
        s.apps=1;s.menu.open=-1;s.cursor_x=256;s.cursor_y=201;
        /* Include a refreshed front at the same address, clipping at both
         * edges, dock overlap, glass, snap corners and a cursor on the body. */
        const int positions[][2]={{157,139},{-45,52},{430,268},{61,100}};
        for(unsigned j=0;j<4;j++) {
            s.windows[1].frame.x=positions[j][0];s.windows[1].frame.y=positions[j][1];
            source_b[GUARD+137]^=0xabcdef;
            desk_clip(&full2,(struct desk_rect){0,0,W,H});
            desktop_draw_ordered(&full2,&s,order,0);
            int hits=0;
            for(int y=0;y<H;y+=157)for(int x=0;x<W;x+=211) {
                desk_clip(&tiled2,(struct desk_rect){x,y,211,157});
                if(desktop_draw_translation(&tiled2,&s,order))hits++;
                else desktop_draw_ordered(&tiled2,&s,order,1);
            }
            assert(hits && !memcmp(a,b,(count+2*GUARD)*sizeof(*a)));
        }
        desk_clip(&tiled2,(struct desk_rect){0,0,W,H});
        s.windows[1].width--;
        assert(!desktop_draw_translation(&tiled2,&s,order));
        s.windows[1].width++;s.windows[1].minimized=1;
        assert(!desktop_draw_translation(&tiled2,&s,order));
    }
    free(source_b);free(source_a);free(b);free(a);
    puts("desktop-scene-density: PASS 2x tiled and partial redraw, mixed fronts, physical stride guards");
}
static void scroll_feedback(void) {
    struct desktop_scene scene={0};
    struct desktop_scroll_trial trial={0};
    desktop_scroll_feedback(&scene,&trial,0,0);
    assert(strstr(scene.notice,"Try both directions"));
    desktop_scroll_feedback(&scene,&trial,-48,0);
    desktop_scroll_feedback(&scene,&trial,-1,0);
    assert(!trial.up && trial.down==2 && strstr(scene.notice,"Try both directions"));
    desktop_scroll_feedback(&scene,&trial,4,0);
    desktop_scroll_feedback(&scene,&trial,0,1);
    assert(trial.up==1 && trial.down==2 && trial.secondary==1);
    assert(strstr(scene.notice,"Both directions seen"));
}

static void connection_indicator(void) {
    struct desktop_scene s={.focus=-1,.apps=1,.automatic_test=1,.notice="Connecting to Wi-Fi"};
    struct desk_canvas a,b;
    assert(!desk_canvas_init(&a,full,W,H,S) && !desk_canvas_init(&b,tiles,W,H,S));
    desk_theme_configure_style(&s.theme,0,0,0,16);
    desk_menu_init(&s.menu);
    struct desk_rect r=desktop_connection_track(W,H);
    desktop_draw(&b,&s);
    const unsigned frames[]={1,65,66,128,129,0};
    for(unsigned i=0;i<sizeof frames/sizeof *frames;i++) {
        s.connection_frame=frames[i];
        desk_clip(&a,(struct desk_rect){0,0,W,H});
        desktop_draw(&a,&s);
        assert(memcmp(full+r.y*S+r.x,tiles+r.y*S+r.x,r.w*sizeof *full));
        desk_clip(&b,r);
        desktop_draw(&b,&s);
        assert(!memcmp(full,tiles,sizeof full));
    }
}

int main(void) {
    connection_indicator();
    scroll_feedback();
    for (unsigned i=0;i<310*260;i++) front[i]=i;
    struct desktop_scene s={.focus=1,.cursor_x=195,.cursor_y=180};
    s.windows[0]=(struct desktop_window){.frame={-5,45,500,350},.pixels=front,
        .width=310,.height=260,.visible=1,.title="Behind"};
    s.windows[1]=(struct desktop_window){.frame={170,120,300,285},.pixels=front,
        .width=310,.height=260,.visible=1,.title="In front"};
    struct desk_canvas a,b;
    assert(desk_canvas_init(&a,full,W,H,S)==0);
    assert(desk_canvas_init(&b,tiles,W,H,S)==0);
    for (int pass=0;pass<7;pass++) {
        desk_theme_configure_style(&s.theme,(unsigned)(pass%3),(unsigned)(pass%3),(unsigned)(pass%3),16);
        if(pass==3) {
            s.apps=1;s.windows[0].application=DESK_APP_TEXT;s.windows[1].application=DESK_APP_PREVIEW;desk_menu_init(&s.menu);
            const struct desk_menu_item menu[]={ {0,DESK_MENU_HEADING,"SrvrOS",""},{1,0,"Settings",""},
                {0,DESK_MENU_HEADING,"File",""},{2,0,"New document","Ctrl-N"},{3,DESK_MENU_DISABLED,"Save","Ctrl-S"} };
            assert(!desk_menu_configure(&s.menu,menu,5,(struct desk_rect){10,0,450,44},(struct desk_rect){0,0,W,H},&desk_font_16));
            struct srv_key_event k={.usage=SRV_KEY_F10,.flags=SRV_KEY_DOWN_EVENT};desk_menu_key(&s.menu,&k);
        }
        if(pass==4) {
            desk_palette_init(&s.launcher);struct desk_palette_item entries[]={{1,"Files","Application"},{5000000000ULL,"Text — Notes","Window"}};
            assert(!desk_palette_open(&s.launcher,"Open application or window",entries,2));
            desk_palette_configure(&s.launcher,(struct desk_rect){0,44,W,H-120});s.launcher_open=1;
        }
        if(pass==5) {
            s.launcher_open=0;s.calendar_open=1;s.calendar_frame=(struct desk_rect){268,52,360,416};
            desk_calendar_init(&s.calendar);desk_calendar_select(&s.calendar,(struct desk_date){2026,10,18});desk_calendar_today(&s.calendar,s.calendar.selected);
            desk_calendar_configure(&s.calendar,(struct desk_rect){284,100,328,272},1,0);desk_ui_init(&s.calendar_ui);
            desk_ui_add(&s.calendar_ui,1,DESK_CONTROL_CALENDAR,&s.calendar,NULL);desk_ui_focus(&s.calendar_ui,1);
            strcpy(s.calendar_date,"Sunday · 2026-10-18");strcpy(s.calendar_zone,"UTC");strcpy(s.clock,"12:34 UTC");
        }
        if(pass==6) {
            s.calendar_open=0;s.windows[0].minimized=1;desk_menu_cancel(&s.menu);desk_popup_init(&s.context);
            const struct desk_menu_item items[]={{1,0,"Open Files",""},{2,0,"Settings",""},{3,0,"SrvrOS Help","F1"}};
            assert(!desk_popup_open(&s.context,items,3,630,470,(struct desk_rect){0,44,W,H-124},&desk_font_16,1));
        }
        for (unsigned i=0;i<S*H;i++) full[i]=tiles[i]=0xdeadbeef;
        int order[DESKD_WINDOWS];desktop_stack(&s,order);
        desk_clip(&a,(struct desk_rect){0,0,W,H}); desktop_draw_ordered(&a,&s,order,0);
        for (int y=0;y<H;y+=29) for (int x=0;x<W;x+=31) {
            desk_clip(&b,(struct desk_rect){x,y,31,29}); desktop_draw(&b,&s);
        }
        assert(memcmp(full,tiles,sizeof(full))==0);
        for (int y=0;y<H;y++) for (int x=W;x<S;x++) assert(full[y*S+x]==0xdeadbeef);
        s.focus=0; s.windows[1].frame.x+=250; s.windows[1].frame.y+=150;
    }
    struct desk_rect frame={32,64,562,365};
    for(unsigned control=DESKTOP_CLOSE;control<=DESKTOP_MINIMIZE;control++) {
        struct desk_rect r=desktop_window_control_rect(frame,control);
        assert(desktop_titlebar_hit(frame,1,r.x+16,r.y+21)==control);
        assert(desktop_titlebar_hit(frame,0,r.x+16,r.y+21)==(control==DESKTOP_CLOSE?control:0));
        assert(!desktop_titlebar_hit(frame,1,r.x+16,r.y+r.h));
    }
    assert(!desktop_titlebar_hit(frame,1,frame.x+frame.w-1,frame.y+20));
    struct desk_rect left,right,center,original={32,64,722,525},unchanged={1,2,3,4};
    for(int width=200;width<4100;width+=37) for(int height=200;height<2200;height+=41) {
        left=unchanged;int possible=desktop_window_placement(width,height,original,DESKTOP_TILE_LEFT,&left);
        if(!possible) { assert(!memcmp(&left,&unchanged,sizeof(left)));continue; }
        assert(desktop_window_placement(width,height,original,DESKTOP_TILE_RIGHT,&right));
        assert(left.x>=8 && left.y>=52 && left.w>=282 && left.h>=285 && left.w<=DESK_MAX_WIDTH+2 && left.h<=DESK_MAX_HEIGHT+45);
        assert(left.x+left.w+8<=right.x && right.x+right.w<=width-8 && right.y+right.h<=height-80);
        assert(desktop_window_placement(width,height,original,DESKTOP_CENTER,&center));
        assert(center.x>=8 && center.y>=52 && center.x+center.w<=width-8 && center.y+center.h<=height-80);
    }
    struct srv_display_layout physical={.outputs={
        [0]={0,0,1600,400}, [7]={200,600,1400,600}, [9]={1599,0,2,1}}};
    struct desktop_layout layout;
    desktop_project(&layout,&physical,1600,1200,800,600);
    assert(layout.views[0].h==200 && layout.views[7].x==100 && layout.views[7].y==300);
    assert(layout.views[7].w==700 && !layout.views[9].w);
    assert(desktop_nearest(&layout,120,249)==0 && desktop_nearest(&layout,120,250)==7);
    int gap_x=30,gap_y=290;
    desktop_project_point(&layout,&gap_x,&gap_y);
    assert(gap_x==100 && gap_y==300);
    assert(desktop_nearest(&layout,INT32_MIN,INT32_MIN)==0);
    assert(desktop_nearest(&layout,INT32_MAX,INT32_MAX)==7);
    struct desk_rect left_view=desktop_viewport(1280,800,1,639),right_view=desktop_viewport(1280,800,1,640);
    assert(left_view.x==0 && left_view.w==640 && right_view.x==640 && right_view.w==640);
    assert(desktop_place_in(right_view,original,DESKTOP_MAXIMIZE_PLACEMENT,&center));
    assert(center.x==648 && center.w==624 && center.y==52 && center.h==668);
    assert(desktop_place_in(left_view,original,DESKTOP_TILE_RIGHT,&right));
    assert(desktop_place_in(right_view,original,DESKTOP_TILE_LEFT,&left));
    assert(right.x+right.w==632 && left.x==648 && left.w==right.w);
    assert(desktop_place_in(right_view,original,DESKTOP_CENTER,&center) && center.x>=648 && center.x+center.w<=1272);
    assert(desktop_snap_trigger(left_view.w,left_view.h,639,100)==DESKTOP_TILE_RIGHT);
    assert(desktop_snap_trigger(right_view.w,right_view.h,640-right_view.x,100)==DESKTOP_TILE_LEFT);
    assert(desktop_viewport(1280,800,0,640).w==1280);
    assert(desktop_viewport(1001,800,1,501).w==500);
    assert(!desktop_window_placement(20000,800,original,DESKTOP_CENTER,&center));
    assert(!desktop_window_placement(800,400,original,DESKTOP_TILE_LEFT,&center));
    assert(!desktop_window_placement(800,600,original,0,&center));
    assert(desktop_snap_trigger(1280,800,0,52)==DESKTOP_MAXIMIZE_PLACEMENT);
    assert(desktop_snap_trigger(1280,800,7,53)==DESKTOP_TILE_LEFT);
    assert(desktop_snap_trigger(1280,800,1272,53)==DESKTOP_TILE_RIGHT);
    assert(!desktop_snap_trigger(1280,800,8,53));
    assert(!desktop_snap_trigger(1280,800,0,720));
    assert(desktop_window_placement(1280,800,original,DESKTOP_MAXIMIZE_PLACEMENT,&center));
    assert(center.x==8 && center.y==52 && center.w==1264 && center.h==668);
    struct desk_rect moved;
    int grabx=632;
    assert(desktop_drag_restore(1280,800,center,original,&grabx,20,640,200,&moved));
    assert(moved.x==279 && moved.y==180 && moved.w==722 && moved.h==525);
    /* Pull a maximized window across the menu and back in the same drag. */
    grabx=632;
    assert(desktop_drag_restore(1280,800,center,original,&grabx,20,640,8,&moved));
    assert(moved.y==44 && grabx==361);
    assert(desktop_window_drag(1280,800,moved,630-grabx,155-20,&moved));
    assert(moved.x==269 && moved.y==135);
    grabx=1240;
    assert(desktop_drag_restore(1280,800,center,original,&grabx,22,2,799,&moved));
    assert(moved.x==160-original.w && moved.y==688 && grabx==708);
    assert(desktop_window_drag(1280,800,moved,755-grabx,350-22,&moved));
    assert(moved.x==47 && moved.y==328);
    assert(desktop_window_drag(1280,800,original,-400,700,&moved));
    assert(moved.x==-400 && moved.y==688 && moved.w==original.w && moved.h==original.h);
    for(int x=-4000;x<=4000;x+=137)for(int y=-4000;y<=4000;y+=271) {
        assert(desktop_window_drag(1280,800,original,x,y,&moved));
        assert(moved.x+original.w>=160 && moved.x<=1120 && moved.y>=44 && moved.y<=688);
        assert(moved.w==original.w && moved.h==original.h);
    }
    assert(desktop_window_drag(1280,800,original,INT64_MIN,INT64_MAX,&moved));
    assert(moved.x==160-original.w && moved.y==688);
    moved=unchanged;assert(!desktop_window_drag(128,100,original,0,0,&moved));assert(!memcmp(&moved,&unchanged,sizeof(moved)));
    struct desk_rect resized,base={100,100,500,400};
    const unsigned directions[]={1,2,4,8,5,6,9,10};
    const int points[][2]={{99,200},{600,200},{300,99},{300,500},{99,99},{600,99},{99,500},{600,500}};
    for(unsigned i=0;i<8;i++) {
        unsigned e=directions[i];
        assert(desktop_resize_hit(base,points[i][0],points[i][1])==e);
        assert(desktop_window_resize(1280,800,base,e,0,0,&resized));
        assert(!memcmp(&base,&resized,sizeof(base)));
        assert(desktop_window_resize(1280,800,base,e,35,30,&resized));
        if(e&1)assert(resized.x+resized.w==base.x+base.w);
        if(e&2)assert(resized.x==base.x);
        if(e&4)assert(resized.y+resized.h==base.y+base.h);
        if(e&8)assert(resized.y==base.y);
        assert(desktop_window_resize(1280,800,base,e,100000,-100000,&resized));
        assert(resized.w>=282 && resized.h>=285 && resized.w<=DESK_MAX_WIDTH+2 && resized.h<=DESK_MAX_HEIGHT+45);
    }
    assert(desktop_window_resize(1280,800,base,5,INT64_MIN,INT64_MAX,&resized));
    assert(resized.x+resized.w==600 && resized.y+resized.h==500 && resized.w<=DESK_MAX_WIDTH+2 && resized.h>=285);
    struct desk_rect offscreen={-400,100,600,400};
    assert(desktop_window_resize(1280,800,offscreen,2,-1000,0,&resized));
    assert(resized.x+resized.w>=160);
    assert(!desktop_resize_hit(base,599,499)); /* client never becomes a resize handle */
    assert(!desktop_resize_hit(base,50,50));
    resized=unchanged;assert(!desktop_window_resize(1280,800,base,3,0,0,&resized));
    assert(!memcmp(&resized,&unchanged,sizeof(resized)));
    struct desktop_scene dock_scene={.focus=2};
    dock_scene.windows[0]=(struct desktop_window){.visible=1,.application=DESK_APP_TEXT,.minimized=1};
    dock_scene.windows[1]=(struct desktop_window){.visible=1,.application=DESK_APP_TEXT};
    dock_scene.windows[2]=(struct desktop_window){.visible=1,.application=DESK_APP_TEXT,.dialog=1};
    dock_scene.windows[3]=(struct desktop_window){.visible=1,.application=DESK_APP_PREVIEW,.minimized=1};
    dock_scene.windows[4]=(struct desktop_window){.visible=1,.application=DESK_APP_HELP};
    struct desktop_dock_entry entries[DESK_APP_COUNT];
    unsigned count=desktop_dock_entries(&dock_scene,1280,800,entries);assert(count==8);
    assert(entries[1].application==DESK_APP_TEXT && entries[1].windows==2 && entries[1].minimized==1 && entries[1].active);
    assert(entries[6].application==DESK_APP_PREVIEW && entries[6].windows==1 && entries[6].minimized==1);
    assert(entries[7].application==DESK_APP_HELP);
    for(unsigned i=0;i<count;i++) {
        struct desk_rect r=entries[i].frame;assert(r.x>=0 && r.x+r.w<=1280);
        assert(desktop_dock_hit(&dock_scene,1280,800,r.x+r.w/2,r.y+20)==entries[i].application);
        if(i)assert(entries[i-1].frame.x+entries[i-1].frame.w==r.x);
    }
    dock_scene.windows[3].visible=0;assert(desktop_dock_entries(&dock_scene,640,480,entries)==7);
    assert(entries[6].application==DESK_APP_HELP);
    for(unsigned app=1;app<=DESK_APP_COUNT;app++)dock_scene.windows[app-1]=(struct desktop_window){.visible=1,.application=app};
    assert(desktop_dock_entries(&dock_scene,640,480,entries)==DESK_APP_COUNT);
    assert(entries[0].frame.x>=8 && entries[DESK_APP_COUNT-1].frame.x+entries[DESK_APP_COUNT-1].frame.w<=632);
    dynamic_damage();
    native_density_scene();
    wallpaper_layouts();
    puts("desktop-scene: PASS overlap, clipping, dynamic drag/scroll damage, stale-size cache, tiled/full equality, stride guards and bounded placement");
    return 0;
}
