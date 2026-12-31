#include "scene.h"
#include <srvros/desktop_protocol.h>
#include <srvros/desktop_apps.h>
#include <srvros/desktop_wallpaper.h>
#include <srvros/desk_wallpaper_draw.h>
#include <stdio.h>
#include <string.h>

/* Count delivered events. The input queue can merge samples, so native
 * report counts remain separate. Positive Y follows upward finger travel. */
void desktop_scroll_feedback(struct desktop_scene *s,struct desktop_scroll_trial *trial,int wheel_y,int secondary) {
    if(wheel_y>0) trial->up++;
    if(wheel_y<0) trial->down++;
    if(secondary) trial->secondary++;
    snprintf(s->notice,sizeof(s->notice),"Scroll up %u    Down %u    Secondary clicks %u    %s",
        trial->up,trial->down,trial->secondary,trial->up && trial->down?"Both directions seen":"Try both directions");
}

unsigned desktop_resize_hit(struct desk_rect r,int x,int y) {
    /* The client and titlebar remain entirely interactive. Corners extend along
     * both outside edges, providing a larger target without stealing controls. */
    int64_t right=(int64_t)r.x+r.w,bottom=(int64_t)r.y+r.h;
    if(x<(int64_t)r.x-6 || x>=right+6 || y<(int64_t)r.y-6 || y>=bottom+6 ||
       (x>=r.x && x<right && y>=r.y && y<bottom))return 0;
    unsigned e=0;
    if(x<r.x || ((y<r.y || y>=bottom) && x<r.x+12))e|=DESKTOP_RESIZE_LEFT;
    else if(x>=right || ((y<r.y || y>=bottom) && x>=right-12))e|=DESKTOP_RESIZE_RIGHT;
    if(y<r.y || ((x<r.x || x>=right) && y<r.y+12))e|=DESKTOP_RESIZE_TOP;
    else if(y>=bottom || ((x<r.x || x>=right) && y>=bottom-12))e|=DESKTOP_RESIZE_BOTTOM;
    return e;
}
static int64_t resize_clamp(int64_t value,int64_t lo,int64_t hi) {
    return value<lo?lo:value>hi?hi:value;
}
int desktop_window_resize(int sw,int sh,struct desk_rect r,unsigned e,int64_t dx,int64_t dy,struct desk_rect *out) {
    if(!out || sw<160 || sh<156 || sw>16384 || sh>16384 ||
       r.w<282 || r.h<285 || r.w>DESK_MAX_WIDTH+2 || r.h>DESK_MAX_HEIGHT+45 ||
       !e || (e&~15u) || (e&3)==3 || (e&12)==12)return 0;
    int64_t right=(int64_t)r.x+r.w,bottom=(int64_t)r.y+r.h;
    dx=resize_clamp(dx,-65536,65536);dy=resize_clamp(dy,-65536,65536);
    if(e&DESKTOP_RESIZE_LEFT) {
        int64_t lo=right-(DESK_MAX_WIDTH+2),hi=right-282;
        if(hi>sw-160)hi=sw-160;
        if(lo>hi)lo=hi;
        r.x=(int)resize_clamp((int64_t)r.x+dx,lo,hi);r.w=(int)(right-r.x);
    } else if(e&DESKTOP_RESIZE_RIGHT) {
        int64_t min=160-(int64_t)r.x;if(min<282)min=282;
        if(min>DESK_MAX_WIDTH+2)min=DESK_MAX_WIDTH+2;
        r.w=(int)resize_clamp((int64_t)r.w+dx,min,DESK_MAX_WIDTH+2);
    }
    if(e&DESKTOP_RESIZE_TOP) {
        int64_t lo=bottom-(DESK_MAX_HEIGHT+45),hi=bottom-285;
        if(lo<44)lo=44;
        if(hi>sh-112)hi=sh-112;
        if(lo>hi)lo=hi;
        r.y=(int)resize_clamp((int64_t)r.y+dy,lo,hi);r.h=(int)(bottom-r.y);
    } else if(e&DESKTOP_RESIZE_BOTTOM) r.h=(int)resize_clamp((int64_t)r.h+dy,285,DESK_MAX_HEIGHT+45);
    *out=r;return 1;
}

int desktop_window_drag(int width,int height,struct desk_rect original,
    int64_t x,int64_t y,struct desk_rect *result) {
    if(!result || width<160 || height<156 || width>16384 || height>16384 ||
       original.w<282 || original.h<285 || original.w>DESK_MAX_WIDTH+2 || original.h>DESK_MAX_HEIGHT+45)return 0;
    int left=160-original.w,right=width-160,bottom=height-80-32;
    original.x=x<left?left:x>right?right:(int)x;
    original.y=y<44?44:y>bottom?bottom:(int)y;
    *result=original;return 1;
}

void desktop_project(struct desktop_layout *layout,const struct srv_display_layout *physical,
                     unsigned pw,unsigned ph,int width,int height) {
    *layout=(struct desktop_layout){0};
    if(!pw || !ph || width<=0 || height<=0 || width>16384 || height>16384)return;
    for(unsigned i=0;i<SRV_DISPLAY_SLOTS;i++) {
        const struct srv_display_rect *r=&physical->outputs[i];
        if(!r->width || !r->height || r->x>=pw || r->y>=ph ||
           r->width>pw-r->x || r->height>ph-r->y)continue;
        int x=(uint64_t)r->x*width/pw,y=(uint64_t)r->y*height/ph;
        int right=(uint64_t)(r->x+r->width)*width/pw,bottom=(uint64_t)(r->y+r->height)*height/ph;
        if(right>x && bottom>y)layout->views[i]=(struct desk_rect){x,y,right-x,bottom-y};
    }
}

unsigned desktop_nearest(const struct desktop_layout *layout,int x,int y) {
    unsigned selected=0;
    uint64_t best=UINT64_MAX;
    for(unsigned i=0;i<SRV_DISPLAY_SLOTS;i++) {
        struct desk_rect r=layout->views[i];
        if(!r.w)continue;
        int64_t dx=x-resize_clamp(x,r.x,r.x+r.w-1),dy=y-resize_clamp(y,r.y,r.y+r.h-1);
        uint64_t distance=(uint64_t)(dx*dx)+(uint64_t)(dy*dy);
        if(distance<best) {selected=i;best=distance;}
        if(!distance)break;
    }
    return selected;
}

void desktop_project_point(const struct desktop_layout *layout,int *x,int *y) {
    struct desk_rect r=layout->views[desktop_nearest(layout,*x,*y)];
    if(!r.w)return;
    *x=resize_clamp(*x,r.x,r.x+r.w-1);
    *y=resize_clamp(*y,r.y,r.y+r.h-1);
}

struct desk_rect desktop_viewport(int width,int height,int pair,int64_t anchor) {
    if(width<1 || height<1 || width>16384 || height>16384)return (struct desk_rect){0};
    if(!pair)return (struct desk_rect){0,0,width,height};
    int seam=(width+1)/2;
    return anchor<seam?(struct desk_rect){0,0,seam,height}:
                       (struct desk_rect){seam,0,width-seam,height};
}

int desktop_place_in(struct desk_rect viewport,struct desk_rect original,
    unsigned placement,struct desk_rect *result) {
    if(viewport.x<0 || viewport.y<0 || viewport.x>16384 || viewport.y>16384 ||
       viewport.w>16384-viewport.x || viewport.h>16384-viewport.y ||
       !desktop_window_placement(viewport.w,viewport.h,original,placement,result))return 0;
    result->x+=viewport.x;result->y+=viewport.y;
    return 1;
}

int desktop_window_placement(int screen_width,int screen_height,struct desk_rect original,
    unsigned placement,struct desk_rect *result) {
    if(!result || screen_width<1 || screen_height<1 || screen_width>16384 || screen_height>16384 ||
       placement<DESKTOP_TILE_LEFT || placement>DESKTOP_MAXIMIZE_PLACEMENT) return 0;
    int available_w=screen_width-16,available_h=screen_height-132;
    if(available_w<282 || available_h<285) return 0;
    int width,height;
    if(placement==DESKTOP_CENTER) {
        width=original.w;height=original.h;
        if(width<282) width=282;
        if(height<285) height=285;
        if(width>available_w) width=available_w;
        if(height>available_h) height=available_h;
    } else {
        width=placement==DESKTOP_MAXIMIZE_PLACEMENT?available_w:(available_w-8)/2;height=available_h;
        if(width<282) return 0;
    }
    if(width>DESK_MAX_WIDTH+2) width=DESK_MAX_WIDTH+2;
    if(height>DESK_MAX_HEIGHT+45) height=DESK_MAX_HEIGHT+45;
    int x=placement==DESKTOP_TILE_LEFT?8:placement==DESKTOP_TILE_RIGHT?screen_width-width-8:(screen_width-width)/2;
    int y=52+(placement==DESKTOP_CENTER?(available_h-height)/2:0);
    *result=(struct desk_rect){x,y,width,height};return 1;
}

/* Mark the target with four separate corners. Connected edges would
 * coalesce into a single screen-sized damage rectangle on every crossing. */
static struct desk_rect snap_corner(struct desk_rect r,unsigned corner) {
    int size=48;
    if(r.w<size)size=r.w;
    if(r.h<size)size=r.h;
    return (struct desk_rect){r.x+((corner&1)?r.w-size:0),
        r.y+((corner&2)?r.h-size:0),size,size};
}
void desktop_snap_damage(struct desk_damage *damage,struct desk_rect frame) {
    for(unsigned i=0;i<4;i++)desk_damage_add(damage,snap_corner(frame,i));
}

unsigned desktop_snap_trigger(int width,int height,int x,int y) {
    if(width<1 || height<156 || x<0 || x>=width || y<0 || y>=height-80)return 0;
    if(y<=52)return DESKTOP_MAXIMIZE_PLACEMENT;
    if(x<8)return DESKTOP_TILE_LEFT;
    if(x>=width-8)return DESKTOP_TILE_RIGHT;
    return 0;
}
int desktop_drag_restore(int width,int height,struct desk_rect placed,struct desk_rect restore,int *grabx,int graby,int x,int y,struct desk_rect *result) {
    if(!grabx || placed.w<=0 || restore.w<=0)return 0;
    /* Reproject the press, never the clamped frame. While crossing the
     * menu or dock, y - frame.y can be outside the title bar entirely. */
    int64_t offset=(int64_t)*grabx*restore.w/placed.w;
    if(offset<0)offset=0;
    if(offset>=restore.w)offset=restore.w-1;
    if(!desktop_window_drag(width,height,restore,(int64_t)x-offset,(int64_t)y-graby,result))return 0;
    *grabx=(int)offset;
    return 1;
}

void desktop_stack(const struct desktop_scene *s,int *order) {
    for(int i=0;i<desktop_capacity(s);i++) order[i]=i;
    for(int i=1;i<desktop_capacity(s);i++) {
        int value=order[i],j=i;
        while(j>0) {
            int previous=order[j-1];
            int higher=value==s->focus || (previous!=s->focus &&
                (desktop_window_at(s,value)->z>desktop_window_at(s,previous)->z ||
                (desktop_window_at(s,value)->z==desktop_window_at(s,previous)->z && value>previous)));
            if(higher) break;
            order[j]=previous;j--;
        }
        order[j]=value;
    }
}
unsigned desktop_dock_entries(const struct desktop_scene *s,int width,int height,
    struct desktop_dock_entry entries[DESK_APP_COUNT]) {
    if(!s || !entries || width<160 || height<156)return 0;
    struct desktop_dock_entry apps[DESK_APP_COUNT]={0};
    for(int i=0;i<desktop_capacity(s);i++) {
        const struct desktop_window *w=desktop_window_at(s,i);
        if(!w->visible || w->application<1 || w->application>DESK_APP_COUNT)continue;
        struct desktop_dock_entry *entry=&apps[w->application-1];
        if(!w->dialog) {entry->windows++;entry->minimized+=w->minimized!=0;}
        entry->active|=s->focus==i && !w->minimized;
    }
    unsigned count=0;
    for(unsigned position=1;position<=desk_dock_count();position++)for(unsigned app=1;app<=DESK_APP_COUNT;app++)
        if(desk_application_info(app)->dock==position) {entries[count]=apps[app-1];entries[count++].application=app;}
    for(unsigned app=1;app<=DESK_APP_COUNT;app++)if(!desk_application_info(app)->dock && apps[app-1].windows) {
        entries[count]=apps[app-1];entries[count++].application=app;
    }
    int cell=(width-24)/(int)count;if(cell>100)cell=100;
    int start=(width-cell*(int)count)/2;
    for(unsigned i=0;i<count;i++)entries[i].frame=(struct desk_rect){start+(int)i*cell,height-68,cell,60};
    return count;
}
struct desk_rect desktop_dock_frame(const struct desktop_scene *s,int width,int height) {
    struct desktop_dock_entry entries[DESK_APP_COUNT];unsigned count=desktop_dock_entries(s,width,height,entries);
    if(!count)return (struct desk_rect){0};
    return (struct desk_rect){entries[0].frame.x-8,height-74,entries[0].frame.w*(int)count+16,70};
}
unsigned desktop_dock_hit(const struct desktop_scene *s,int width,int height,int x,int y) {
    struct desktop_dock_entry entries[DESK_APP_COUNT];unsigned count=desktop_dock_entries(s,width,height,entries);
    for(unsigned i=0;i<count;i++)if(desk_widget_contains(entries[i].frame,x,y))return entries[i].application;
    return 0;
}
static void icon(struct desk_canvas *c,int app,int x,int y,const struct desk_theme *t) {
    if(app==DESK_APP_FILES) {
        desk_fill(c,(struct desk_rect){x,y+2,12,6},t->chrome_border);
        desk_fill(c,(struct desk_rect){x,y+7,30,19},t->chrome_border);
        desk_fill(c,(struct desk_rect){x+1,y+10,28,15},t->selected);
    } else if(app==DESK_APP_TEXT) {
        desk_fill(c,(struct desk_rect){x+4,y,23,29},t->chrome_border);
        desk_fill(c,(struct desk_rect){x+5,y+1,21,27},t->field?t->field:t->surface);
        for(int i=0;i<4;i++) desk_fill(c,(struct desk_rect){x+9,y+7+i*5,i==3?8:13,1},t->chrome_border);
    } else if(app==DESK_APP_CALCULATOR) {
        desk_fill(c,(struct desk_rect){x+3,y,25,29},t->chrome_border);
        desk_fill(c,(struct desk_rect){x+6,y+3,19,7},t->selected);
        for(int i=0;i<6;i++) desk_fill(c,(struct desk_rect){x+6+(i%3)*7,y+14+(i/3)*7,5,5},t->field?t->field:t->surface);
    } else if(app==DESK_APP_SYSTEM) {
        desk_fill(c,(struct desk_rect){x,y+1,31,23},t->chrome_border);
        desk_fill(c,(struct desk_rect){x+2,y+3,27,19},t->field?t->field:t->surface);
        for(int i=0;i<4;i++) desk_fill(c,(struct desk_rect){x+5+i*6,y+18-i*3,3,3+i*3},t->chrome_border);
        desk_fill(c,(struct desk_rect){x+11,y+24,9,4},t->chrome_border);
    } else if(app==DESK_APP_TERMINAL) {
        desk_fill(c,(struct desk_rect){x,y+1,31,26},t->chrome_border);
        desk_fill(c,(struct desk_rect){x+2,y+3,27,22},t->field?t->field:t->surface);
        desk_text(c,&desk_font_16,x+5,y+3,">_",t->accent);
    } else if(app==DESK_APP_SETTINGS) {
        for(int i=0;i<3;i++) {
            desk_fill(c,(struct desk_rect){x+2,y+5+i*9,27,2},t->chrome_border);
            desk_fill(c,(struct desk_rect){x+7+(i%2)*12,y+2+i*9,5,8},t->accent);
        }
    } else {
        char label[]={desk_application_info(app)->title[0],0};if(app==DESK_APP_HELP)label[0]='?';
        desk_fill(c,(struct desk_rect){x+1,y+1,29,27},t->chrome_border);
        desk_fill(c,(struct desk_rect){x+2,y+2,27,25},t->field?t->field:t->surface);
        desk_text(c,&desk_font_20,x+9,y+1,label,t->accent);
    }
}
static const struct desk_theme *scene_theme(const struct desktop_scene *s) { return s->theme.body?&s->theme:&desk_theme_quiet; }
static void dock(struct desk_canvas *c,const struct desktop_scene *s) {
    const struct desk_theme *t=scene_theme(s);
    struct desktop_dock_entry entries[DESK_APP_COUNT];unsigned count=desktop_dock_entries(s,c->width,c->height,entries);
    struct desk_rect frame=desktop_dock_frame(s,c->width,c->height);
    desk_theme_glass(c,frame,t->chrome_top,t->chrome_bottom,t->glass_alpha,t->corner_radius);
    desk_fill(c,(struct desk_rect){frame.x+8,frame.y+1,frame.w-16,1},0xffffff);
    for(unsigned i=0;i<count;i++) {
        struct desktop_dock_entry entry=entries[i];unsigned app=entry.application;struct desk_rect r=entry.frame;
        const char *name=desk_application_info(app)->title;
        if(entry.active) desk_theme_selection(c,(struct desk_rect){r.x+2,r.y+1,r.w-4,r.h-3},t);
        struct desk_rect clip=c->clip;desk_clip(c,desk_intersect(clip,r));
        int x=r.x+(r.w-32)/2;icon(c,app,x,r.y+2,t);
        int text=desk_text_width(&desk_font_16,name);
        desk_label_ellipsis(c,(struct desk_rect){text<=r.w-8?r.x+(r.w-text)/2:r.x+4,r.y+34,r.w-8,22},&desk_font_16,name,0x252a30);
        if(entry.windows) {
            struct desk_rect mark={r.x+(r.w-24)/2,r.y+55,24,4};desk_fill(c,mark,t->accent);
            if(entry.minimized==entry.windows)desk_fill(c,desk_widget_inset(mark,1),0xe8ebef);
        }
        if(entry.windows>1 && r.w>=40) {
            char text[16];if(entry.windows>99)strcpy(text,"99+");else snprintf(text,sizeof(text),"%u",entry.windows);
            int width=desk_text_width(&desk_font_16,text)+6;
            int badge=x+20;if(badge+width>r.x+r.w-2)badge=r.x+r.w-width-2;
            desk_fill(c,(struct desk_rect){badge,r.y,width,20},t->accent);
            desk_text(c,&desk_font_16,badge+3,r.y,text,0xffffff);
        }
        c->clip=clip;
    }
}

struct desk_rect desktop_window_control_rect(struct desk_rect frame,unsigned control) {
    if(control<DESKTOP_CLOSE || control>DESKTOP_MINIMIZE) return (struct desk_rect){0};
    return (struct desk_rect){frame.x+frame.w-8-32*(int)control,frame.y+1,32,42};
}
unsigned desktop_titlebar_hit(struct desk_rect frame,int standard,int x,int y) {
    for(unsigned control=DESKTOP_CLOSE;control<=(standard?DESKTOP_MINIMIZE:DESKTOP_CLOSE);control++) {
        struct desk_rect r=desktop_window_control_rect(frame,control);
        if(x>=r.x && x<r.x+r.w && y>=r.y && y<r.y+r.h) return control;
    }
    return 0;
}
static void window_control(struct desk_canvas *c,struct desk_rect frame,unsigned control,int restored,int focused,const struct desk_theme *t) {
    struct desk_rect hit=desktop_window_control_rect(frame,control);
    if(t->style==DESK_THEME_AQUA) {
        /* Keep the established hit targets and order; only the visual changes. */
        uint32_t top=0xe5e6e8,bottom=0xb9bdc2;
        if(focused) {
            top=control==DESKTOP_CLOSE?0xffb1aa:control==DESKTOP_MINIMIZE?0xffe59c:0xb9e7b3;
            bottom=control==DESKTOP_CLOSE?0xe5695c:control==DESKTOP_MINIMIZE?0xe9ba51:0x76b96a;
        }
        desk_theme_glass(c,(struct desk_rect){hit.x+6,hit.y+10,20,20},t->border,t->border,255,8);
        desk_theme_glass(c,(struct desk_rect){hit.x+7,hit.y+11,18,18},top,bottom,255,8);
        uint32_t ink=focused?t->text:t->muted;int x=hit.x+12,y=hit.y+16;
        if(control==DESKTOP_MINIMIZE)desk_fill(c,(struct desk_rect){x-1,y+4,10,2},ink);
        else if(control==DESKTOP_MAXIMIZE) {
            desk_fill(c,(struct desk_rect){x-1,y+4,10,2},ink);
            if(!restored)desk_fill(c,(struct desk_rect){x+3,y,2,10},ink);
        } else for(int n=0;n<7;n++) {
            desk_fill(c,(struct desk_rect){x+n,y+1+n,1,1},ink);
            desk_fill(c,(struct desk_rect){x+6-n,y+1+n,1,1},ink);
        }
        return;
    }
    struct desk_rect box={hit.x+2,hit.y+5,28,30};
    uint32_t ink=focused?0x354352:0x596572,bg=focused?0xf0f1f3:0xe8ebef;
    desk_theme_panel(c,box,t,0,0);
    if(control==DESKTOP_CLOSE && focused) {
        desk_theme_gradient(c,desk_widget_inset(box,1),0xe59085,0xb94e43);
        ink=0xffffff;
    }
    int x=hit.x+9,y=hit.y+14;
    if(control==DESKTOP_MINIMIZE) desk_fill(c,(struct desk_rect){x,y+10,14,2},ink);
    else if(control==DESKTOP_MAXIMIZE) {
        if(restored) {
            desk_fill(c,(struct desk_rect){x+3,y-3,12,11},ink);
            desk_fill(c,(struct desk_rect){x+5,y-1,8,7},bg);
        }
        desk_fill(c,(struct desk_rect){x,y,14,12},ink);
        desk_fill(c,(struct desk_rect){x+2,y+3,10,7},bg);
    } else for(int n=0;n<10;n++) {
        desk_fill(c,(struct desk_rect){x+2+n,y+1+n,2,2},ink);
        desk_fill(c,(struct desk_rect){x+11-n,y+1+n,2,2},ink);
    }
}
static void draw_decorations(struct desk_canvas *c,const struct desktop_window *w,int focused,int standard,const struct desk_theme *t,int skip_body,int skip_content,int optimize) {
    if (!w->visible || w->minimized) return;
    struct desk_rect r=w->frame;
    /* Shadow stays inside the established right+5 / bottom+7 damage bounds.
       Do not tint beneath the window itself: title glass sees the scene below. */
    if(r.w>0 && r.h>0) {
        for(unsigned edge=0;edge<5;edge++)
            desk_theme_glass(c,(struct desk_rect){r.x+r.w+(int)edge,r.y+7,1,r.h},0x263647,0x263647,72-edge*12,0);
        for(unsigned edge=0;edge<7;edge++)
            desk_theme_glass(c,(struct desk_rect){r.x+5,r.y+r.h+(int)edge,r.w-5,1},0x263647,0x263647,72-edge*9,0);
    }
    if(r.w>=128 && r.h>=45) {
        desk_fill(c,(struct desk_rect){r.x,r.y+44,1,r.h-44},t->chrome_border);
        desk_fill(c,(struct desk_rect){r.x+r.w-1,r.y+44,1,r.h-44},t->chrome_border);
        desk_fill(c,(struct desk_rect){r.x+1,r.y+r.h-1,r.w-2,1},t->chrome_border);
        /* A cached surface can lag a resize. Only omit the underpaint
         * when the entire body will be replaced by this client. */
        int replaces=optimize && !skip_content && w->pixels && w->width>=r.w-2 && w->height>=r.h-45;
        if(!skip_body && !replaces)desk_fill(c,(struct desk_rect){r.x+1,r.y+44,r.w-2,r.h-45},t->surface);
    } else {
        desk_fill(c,(struct desk_rect){r.x,r.y+44,r.w,r.h-44},t->chrome_border);
        desk_fill(c,(struct desk_rect){r.x+1,r.y+44,r.w-2,r.h-45},t->surface);
    }
    desk_theme_glass(c,(struct desk_rect){r.x,r.y,r.w,44},t->chrome_top,t->chrome_bottom,
        focused?t->glass_alpha:(unsigned)((t->glass_alpha+255)/2),t->corner_radius);
    if(t->style!=DESK_THEME_AQUA)
        desk_theme_glass(c,(struct desk_rect){r.x+3,r.y+2,r.w-6,18},0xffffff,t->chrome_top,t->style==DESK_THEME_AERO?52:32,1);
    desk_fill(c,(struct desk_rect){r.x+8,r.y+1,r.w-16,1},0xffffff);
    struct desk_rect clip=c->clip;
    desk_clip(c,desk_intersect(clip,(struct desk_rect){r.x+16,r.y+1,r.w-(standard?126:62),41}));
    /* Low-opacity, theme-colored layers soften the background under the text
       without an opaque label. All layers stay within the title clip. */
    int title_width=desk_text_width(&desk_font_16,w->title);
    int title_limit=r.w-(standard?128:64);
    if(title_width>title_limit)title_width=title_limit;
    if(title_width>0 && t->style!=DESK_THEME_AQUA) {
        desk_theme_glass(c,(struct desk_rect){r.x+12,r.y+5,title_width+16,31},t->chrome_top,t->chrome_top,20,8);
        desk_theme_glass(c,(struct desk_rect){r.x+14,r.y+7,title_width+12,27},t->chrome_top,t->chrome_top,30,7);
        desk_theme_glass(c,(struct desk_rect){r.x+16,r.y+9,title_width+8,23},t->chrome_top,t->chrome_top,48,6);
        desk_theme_glass(c,(struct desk_rect){r.x+17,r.y+10,title_width+6,21},t->chrome_top,t->chrome_top,60,5);
    }
    int title_x=r.x+18;
    if(t->style==DESK_THEME_AQUA && title_width<title_limit)
        title_x+=(title_limit-title_width)/2;
    desk_label_ellipsis(c,(struct desk_rect){title_x,r.y+12,r.x+r.w-(standard?110:46)-title_x,24},&desk_font_16,w->title,t->text);
    c->clip=clip;
    for(unsigned control=DESKTOP_CLOSE;control<=(standard?DESKTOP_MINIMIZE:DESKTOP_CLOSE);control++)
        window_control(c,r,control,w->maximized,focused,t);
    desk_fill(c,(struct desk_rect){r.x+1,r.y+43,r.w-2,1},t->chrome_border);
}

static void draw_window(struct desk_canvas *c,const struct desktop_window *w,int focused,int standard,const struct desk_theme *t,int skip_body,int skip_content,int optimize) {
    if(!w->visible || w->minimized)return;
    struct desk_rect r=w->frame;
    if(w->maximized&DESK_WINDOW_FULLSCREEN) {
        if(!skip_body && (!w->pixels || w->width<r.w-2 || w->height<r.h-45))
            desk_fill(c,desktop_body(r),0);
    } else draw_decorations(c,w,focused,standard,t,skip_body,skip_content,optimize);
    if (w->pixels && !skip_body && !skip_content) {
        struct desk_rect content={r.x+1,r.y+44,w->width,w->height};
        struct desk_rect visible=desk_intersect(c->clip,
            desk_intersect(content,(struct desk_rect){r.x+1,r.y+44,r.w-2,r.h-45}));
        unsigned density=desk_canvas_scale(c),source_density=w->scale?w->scale:1;
        struct desk_rect physical=desk_canvas_physical_rect(c,visible);
        if(optimize && density==source_density && physical.w && physical.h) {
            /* Equal densities are the common drag path. Preserve source
             * pitch when the viewport clips either edge of the surface. */
            size_t pitch=(size_t)w->width*source_density;
            size_t sx=physical.x-content.x*(int)density;
            size_t sy=physical.y-content.y*(int)density;
            for(int y=0;y<physical.h;y++) {
                const uint32_t *src=w->pixels+(sy+y)*pitch+sx;
                uint32_t *dst=c->pixels+(size_t)(physical.y+y)*c->stride+physical.x;
                for(int x=0;x<physical.w;x++)dst[x]=src[x];
            }
        } else for(int y=physical.y;y<physical.y+physical.h;y++) {
            unsigned sy=(y-content.y*(int)density)*source_density/density;
            for(int x=physical.x;x<physical.x+physical.w;x++) {
                unsigned sx=(x-content.x*(int)density)*source_density/density;
                c->pixels[(size_t)y*c->stride+x]=w->pixels[(size_t)sy*w->width*source_density+sx];
            }
        }
        c->pixel_writes+=(uint64_t)physical.w*physical.h;
    }
}
struct desk_rect desktop_clock_rect(int width,const char *clock) {
    int text=desk_text_width(&desk_font_16,clock);return (struct desk_rect){width-text-24,0,text+24,44};
}
struct desk_rect desktop_battery_rect(int width,const char *clock) {
    struct desk_rect r=desktop_clock_rect(width,clock);return (struct desk_rect){r.x-238,0,140,44};
}
struct desk_rect desktop_sound_rect(int width,const char *clock) {
    struct desk_rect r=desktop_battery_rect(width,clock);return (struct desk_rect){r.x-72,0,68,44};
}
struct desk_rect desktop_wifi_rect(int width,const char *clock) {
    struct desk_rect r=desktop_sound_rect(width,clock);return (struct desk_rect){r.x-108,0,104,44};
}
struct desk_rect desktop_alert_rect(int width,const char *clock) {
    struct desk_rect r=desktop_clock_rect(width,clock);return (struct desk_rect){r.x-94,0,90,44};
}
static void calendar_panel(struct desk_canvas *c,const struct desktop_scene *s) {
    const struct desk_theme *t=scene_theme(s);
    struct desk_rect r=s->calendar_frame,clip=c->clip;
    desk_fill(c,(struct desk_rect){r.x+4,r.y+5,r.w,r.h},0x697b90);
    desk_fill(c,r,t->border);desk_fill(c,desk_widget_inset(r,1),t->surface);
    desk_clip(c,desk_intersect(clip,r));
    desk_label_draw(c,(struct desk_rect){r.x+16,r.y+12,140,28},&desk_font_20,"Calendar",t->text);
    desk_label_draw(c,(struct desk_rect){r.x+r.w-148,r.y+16,132,24},&desk_font_16,s->calendar_zone,t->muted);
    desk_ui_draw(c,&s->calendar_ui,t);
    desk_label_draw(c,(struct desk_rect){r.x+16,r.y+r.h-82,r.w-32,24},&desk_font_16,s->calendar_date,t->text);
    desk_clip(c,clip);
}
/* Only the opaque client body of a higher window proves coverage. */
static int covered_by_body(const struct desktop_scene *s,const int *order,int n,struct desk_rect area,struct desk_rect clip) {
    area=desk_intersect(area,clip);
    if(area.w<=0 || area.h<=0)return 0;
    for(int higher=desktop_capacity(s)-1;higher>n;higher--) {
        const struct desktop_window *cover=desktop_window_at(s,order[higher]);
        struct desk_rect r=cover->frame;
        if(!cover->visible || cover->minimized || r.w<128 || r.h<45)continue;
        struct desk_rect opaque={r.x+1,r.y+44,r.w-2,r.h-45};
        if(area.x>=opaque.x && area.y>=opaque.y &&
           (int64_t)area.x+area.w<=(int64_t)opaque.x+opaque.w &&
           (int64_t)area.y+area.h<=(int64_t)opaque.y+opaque.h)return 1;
    }
    return 0;
}
static int content_covered(const struct desktop_scene *s,const int *order,int n,struct desk_rect clip) {
    const struct desktop_window *w=desktop_window_at(s,order[n]);
    if(!w->visible || w->minimized || !w->pixels || w->frame.w<128 || w->frame.h<45)return 0;
    struct desk_rect content={w->frame.x+1,w->frame.y+44,w->width,w->height};
    content=desk_intersect(content,(struct desk_rect){w->frame.x+1,w->frame.y+44,w->frame.w-2,w->frame.h-45});
    return covered_by_body(s,order,n,content,clip);
}
void desktop_draw(struct desk_canvas *c,const struct desktop_scene *s) {
    int inline_order[DESKD_WINDOWS];int *order=s->order?s->order:inline_order;
    desktop_stack(s,order);desktop_draw_ordered(c,s,order,1);
}
static void draw_layers(struct desk_canvas *c,const struct desktop_scene *s,
    const int *order,int end,int occlusion) {
    const struct desk_theme *t=scene_theme(s);
    struct desk_rect desktop={0,0,c->width,c->height};
    if(!s->wallpaper_pixels || s->wallpaper_layout==DESK_WALLPAPER_FIT || s->wallpaper_layout==DESK_WALLPAPER_CENTER) {
        const struct desk_wallpaper *wallpaper=desk_wallpaper_preset((unsigned)s->wallpaper);
        desk_theme_gradient(c,desktop,wallpaper->top,wallpaper->bottom);
    }
    if(s->wallpaper_pixels) desk_wallpaper_draw_layout(c,desktop,s->wallpaper_pixels,s->wallpaper_width,
        s->wallpaper_height,s->wallpaper_layout,s->wallpaper_output_scale);
    desk_theme_glass(c,(struct desk_rect){0,0,c->width,44},t->chrome_top,t->chrome_bottom,t->glass_alpha,0);
    desk_fill(c,(struct desk_rect){0,43,c->width,1},t->chrome_border);
    if(s->apps) {
        desk_menu_bar_draw(c,&s->menu,t);
        if(s->calendar_open) desk_fill(c,desktop_clock_rect(c->width,s->clock),t->selected);
        struct desk_rect alerts=desktop_alert_rect(c->width,s->clock);char label[24];unsigned unread=desktop_notifications_unread(&s->notifications.store);
        if(s->notifications.opened || unread) desk_fill(c,alerts,t->selected);
        if(unread) snprintf(label,sizeof(label),"Alerts %u",unread);else strcpy(label,"Alerts");
        desk_label_draw(c,(struct desk_rect){alerts.x+6,12,alerts.w-12,24},&desk_font_16,label,t->text);
        if(s->battery[0]) desk_label_draw(c,(struct desk_rect){alerts.x-144,12,140,24},&desk_font_16,s->battery,t->muted);
        if(s->wifi[0]) {
            struct desk_rect w=desktop_wifi_rect(c->width,s->clock);
            desk_label_draw(c,(struct desk_rect){w.x+4,12,w.w-8,24},&desk_font_16,s->wifi,t->text);
        }
        if(s->sound_visible) {
            struct desk_rect sound=desktop_sound_rect(c->width,s->clock);
            desk_label_draw(c,(struct desk_rect){sound.x+6,12,sound.w-12,24},&desk_font_16,"Sound",t->text);
        }
        int clock_width=desk_text_width(&desk_font_16,s->clock);
        desk_label_draw(c,(struct desk_rect){c->width-clock_width-16,12,clock_width,24},&desk_font_16,s->clock,0x596572);
    } else desk_text(c,&desk_font_16,24,12,s->trackpad_trial?"SrvrOS   /   Trackpad trial":"SrvrOS   /   Desktop",0x252a30);
    if(!s->apps && s->battery[0])desk_label_draw(c,(struct desk_rect){c->width-180,12,164,24},&desk_font_16,s->battery,t->muted);
    if(!s->apps) desk_text(c,&desk_font_16,24,c->height-30,s->notice[0]?s->notice:s->trackpad_trial==3?s->io_status:
        s->trackpad_trial>=2?"Two fingers: scroll   Move / press-drag   Type to test   Esc: save checks":
        s->trackpad_trial?"One finger: move / press-drag   Type to test   Esc: save checks":
        "Tab: switch window   Ctrl-N: open study   Esc: console",0x354352);
    if (s->trackpad_trial==1 && c->height>=700) {
        const char *steps[]={
            "1. Move one finger in all directions. Try slow aiming and long swipes.",
            "2. Type a few letters. Physically click Text size once. Check the change.",
            "3. Press and hold the title bar. Move the window, then release.",
            "4. Move again. The window should stay put. Repeat the drag.",
            "5. Press Escape for the final input and save checks."
        };
        int y=c->height-196;
        desk_fill(c,(struct desk_rect){24,y,c->width-48,144},0xe8ebef);
        for (unsigned i=0;i<sizeof(steps)/sizeof(*steps);i++)
            desk_text(c,&desk_font_16,40,y+12+24*i,steps[i],0x252a30);
    }
    if (s->trackpad_trial>=2 && c->height>=700) {
        int y=c->height-269;
        desk_fill(c,(struct desk_rect){24,y,c->width-48,218},0xe8ebef);
        const char *steps[]={
            "Trackpad checks - take your time",
            "1. Drag the scrollbar thumb; move outside the window while held, then release.",
            "   Click the pale track above/below it. Also check two-finger scrolling.",
            "2. Hold a letter key while brushing the pad lightly. Do not press the pad.",
            "   The pointer should stay still. Release the key AND lift your hand; try moving again.",
            "3. Without typing, rest a palm edge on the pad. Note any unwanted movement.",
            "   Lift completely, then check normal movement, clicking, dragging and resizing.",
            "4. Press Escape for live filter counters and the final save instructions."
        };
        const char *scroll_steps[]={
            "Two-finger scrolling  /  Pointer speed 4 with acceleration",
            "1. Move the pointer over the numbered lines in Type study.",
            "2. Slide two fingers UP together without pressing. Watch the lines move.",
            "3. Reverse direction. Try short strokes and a long swipe each way.",
            "4. Lift both fingers. Check for cursor jumps or continued scrolling.",
            "5. Type a few letters and physically click Text size. Check precise aiming.",
            "6. Press and drag the title bar with one finger. Release and move again.",
            "7. Press Escape for the final input checks and USB save."
        };
        const char *air62_tap_steps[]={
            "Two-finger scrolling with taps enabled  /  Speed 4 with acceleration",
            "1. Aim over the numbered lines. Slide two fingers UP without pressing.",
            "2. Slide DOWN. Try long and short strokes. Check both counts below.",
            "3. Watch for unwanted clicks. Lightly tap Text size with one finger.",
            "4. Tap with two fingers, then press with two. Expect two secondary clicks.",
            "5. Hold A and brush the pad. Release A, lift fully and wait a second.",
            "6. Scroll both ways again. Physically click Text size and drag the title bar.",
            "7. Check for both directions below. Escape opens the save checks."
        };
        const char *tap_steps[]={
            "Tap-to-click and typing suppression - both enabled",
            "1. Lightly tap Text size with one finger; it should activate once. Do not press.",
            "2. Hold A and brush the pad without clicking: the pointer should stay still.",
            "   Release A AND lift fully, then touch again: pointer movement should resume.",
            "3. Repeat taps after typing. Scroll and physically click/drag: no extra click.",
            "4. Optional: short two-finger taps. Long holds and scrolling must not tap.",
            "5. Escape opens live tap/filter counters. Follow checks, clear, type AaZz09.",
            "   Enter saves. Wait for USB unmount; the test halts for manual restart."
        };
        const char *io_steps[]={
            s->io_next[0]?s->io_next:"Input + USB file work - keep testing while the status below says RUNNING",
            "1. Press Space to start USB work, then type, scroll, drag and resize.",
            "2. Two studies are ready. Tab switches focus; type 32+ characters in both.",
            "3. Click AND HOLD the scrollbar thumb, press Tab while held, then release.",
            "   Moving afterward must NOT continue the old drag. Try a fresh drag.",
            "4. Test until 16+ rounds, 100+ active samples and 32+ text samples; all checks OK.",
            "5. Escape stops file work after its current round, then shows save checks.",
            s->io_check[0]?s->io_check:"   Complete all coverage counters below before Escape."
        };
        for (unsigned i=0;i<sizeof(steps)/sizeof(*steps);i++)
            desk_text(c,&desk_font_16,40,y+12+24*i,s->trackpad_trial==6?air62_tap_steps[i]:s->trackpad_trial==5?scroll_steps[i]:s->trackpad_trial==4?tap_steps[i]:s->trackpad_trial==3?io_steps[i]:steps[i],i?0x354352:0x252a30);
    }
    for(int n=0;n<end;n++) {
        const struct desktop_window *w=desktop_window_at(s,order[n]);
        struct desk_rect r=w->frame;
        int bounded=w->visible && !w->minimized && r.w>=128 && r.h>=45;
        if(occlusion && bounded && covered_by_body(s,order,n,(struct desk_rect){r.x,r.y,r.w+5,r.h+7},c->clip))continue;
        int skip_body=occlusion && bounded && covered_by_body(s,order,n,(struct desk_rect){r.x+1,r.y+44,r.w-2,r.h-45},c->clip);
        int skip_content=occlusion && !skip_body && content_covered(s,order,n,c->clip);
        draw_window(c,w,order[n]==s->focus,s->apps,t,skip_body,skip_content,occlusion);
    }
}

/* For large moves, the old and new window rectangles merge into one
 * damage clip. Paint the layers underneath only in the four disjoint
 * strips outside the front window's opaque body. Its glass title and
 * shadows still need the true backdrop. Keep small clips single-pass. */
static void draw_stack(struct desk_canvas *c,const struct desktop_scene *s,
    const int *order,int occlusion) {
    struct desk_rect clip=c->clip;
    int count=desktop_capacity(s);
    if(occlusion && (int64_t)clip.w*clip.h>=16384) {
        for(int n=count-1;n>=0;n--) {
            const struct desktop_window *w=desktop_window_at(s,order[n]);
            if(!w->visible || w->minimized)continue;
            struct desk_rect r=w->frame;
            if((w->maximized&DESK_WINDOW_FULLSCREEN) || r.w<128 || r.h<45)break;
            struct desk_rect body=desk_intersect(clip,(struct desk_rect){r.x,r.y+44,r.w,r.h-44});
            if((int64_t)body.w*body.h*2<(int64_t)clip.w*clip.h)break;
            int right=body.x+body.w,bottom=body.y+body.h;
            struct desk_rect strips[]={
                {clip.x,clip.y,clip.w,body.y-clip.y},
                {clip.x,bottom,clip.w,clip.y+clip.h-bottom},
                {clip.x,body.y,body.x-clip.x,body.h},
                {right,body.y,clip.x+clip.w-right,body.h}
            };
            for(unsigned i=0;i<4;i++)if(strips[i].w && strips[i].h) {
                desk_clip(c,strips[i]);
                draw_layers(c,s,order,n,1);
            }
            desk_clip(c,clip);
            draw_window(c,w,order[n]==s->focus,s->apps,scene_theme(s),0,0,1);
            return;
        }
    }
    draw_layers(c,s,order,count,occlusion);
}

static void draw_pointer_image(struct desk_canvas *c,const struct desktop_scene *s) {
    const struct desktop_bitmap *b=s->pointer_image;
    if(!b)return;
    struct desk_rect box={s->cursor_x+b->x,s->cursor_y+b->y,b->width,b->height};
    struct desk_rect clip=desk_intersect(c->clip,box);
    unsigned scale=desk_canvas_scale(c);
    for(int y=clip.y;y<clip.y+clip.h;y++)for(int x=clip.x;x<clip.x+clip.w;x++) {
        uint32_t src=b->pixels[(y-box.y)*b->width+x-box.x];
        unsigned alpha=src>>24;
        if(!alpha)continue;
        for(unsigned j=0;j<scale;j++)for(unsigned i=0;i<scale;i++) {
            uint32_t *dest=&c->pixels[(y*scale+j)*c->stride+x*scale+i];
            uint32_t rgb=0;
            for(unsigned k=0;k<24;k+=8) {
                unsigned value=((src>>k)&255)+(((*dest>>k)&255)*(255-alpha)+127)/255;
                rgb|=(value>255?255:value)<<k;
            }
            *dest=rgb;
            c->pixel_writes++;
        }
    }
}

static void draw_overlays(struct desk_canvas *c,const struct desktop_scene *s) {
    const struct desk_theme *t=scene_theme(s);
    if(s->snap_preview) for(unsigned i=0;i<4;i++) {
        struct desk_rect r=snap_corner(s->snap_frame,i);
        if(r.w<4 || r.h<4)continue;
        desk_theme_glass(c,r,t->accent,t->accent,70,0);
        desk_fill(c,(struct desk_rect){r.x,r.y+((i&2)?r.h-4:0),r.w,4},t->accent);
        desk_fill(c,(struct desk_rect){r.x+((i&1)?r.w-4:0),r.y,4,r.h},t->accent);
    }
    if(s->apps) {
        struct desk_rect bar=desktop_dock_frame(s,c->width,c->height);
        if(!desktop_fullscreen_at(s,bar.x+bar.w/2,bar.y+bar.h/2))dock(c,s);
        if(s->notice[0]) {
            if(s->automatic_test) {
                struct desk_rect banner={16,c->height-112,c->width-32,36};
                desk_fill(c,banner,t->border);
                desk_fill(c,desk_widget_inset(banner,1),t->surface);
                if(s->connection_frame && c->width>=480) {
                    struct desk_rect track=desktop_connection_track(c->width,c->height);
                    unsigned phase=(s->connection_frame-1)%128;
                    desk_fill(c,track,t->border);
                    track.x+=2*(int)(phase<=64?phase:128-phase);
                    track.w=32;
                    desk_fill(c,track,t->accent);
                }
            }
            desk_text(c,&desk_font_16,24,c->height-98,s->notice,0x2674b8);
        }
        desk_menu_popup_draw(c,&s->menu,t);
        if(s->calendar_open) calendar_panel(c,s);
        if(s->launcher_open) desk_palette_draw(c,&s->launcher,t);
        if(s->notifications.opened || (!s->launcher_open && !s->calendar_open && s->menu.open<0 && !desk_popup_active(&s->context))) desktop_notice_view_draw(c,&s->notifications,t);
    }
    if(s->apps) desk_popup_draw(c,&s->context,t);
    draw_pointer_image(c,s);
    if(s->cursor_shape!=DESK_SHAPE_BITMAP && s->cursor_shape!=DESK_SHAPE_HIDDEN)
        desktop_cursor_draw(c,s->cursor_x,s->cursor_y,s->cursor_icon,s->cursor_scale,s->cursor_shape);
}

void desktop_draw_ordered(struct desk_canvas *c,const struct desktop_scene *s,
    const int *order,int occlusion) {
    draw_stack(c,s,order,occlusion);
    draw_overlays(c,s);
}

/* Borrow only the current top client's opaque pixels. Never translate a
 * composed framebuffer: title glass, shadow, cursor and dock depend on the
 * new position. Leave partial publications and mixed geometry to the oracle. */
int desktop_draw_translation(struct desk_canvas *c,const struct desktop_scene *s,const int *order) {
    int top=desktop_capacity(s)-1;
    if(top<0 || s->focus<0 || order[top]!=s->focus || desk_canvas_scale(c)!=2)return 0;
    const struct desktop_window *w=desktop_window_at(s,s->focus);
    struct desk_rect r=w->frame,clip=c->clip;
    if((w->maximized&DESK_WINDOW_FULLSCREEN) || !w->visible || w->minimized || !w->pixels || r.w<128 || r.h<=45 ||
       w->width!=r.w-2 || w->height!=r.h-45 || w->scale>2)return 0;
    struct desk_rect body={r.x+1,r.y+44,w->width,w->height};
    struct desk_rect b=desk_intersect(clip,body);
    if(b.w<=0 || b.h<=0)return 0;
    struct desk_rect strips[]={
        {clip.x,clip.y,clip.w,b.y-clip.y},
        {clip.x,b.y+b.h,clip.w,clip.y+clip.h-b.y-b.h},
        {clip.x,b.y,b.x-clip.x,b.h},
        {b.x+b.w,b.y,clip.x+clip.w-b.x-b.w,b.h}
    };
    for(unsigned i=0;i<4;i++)if(strips[i].w && strips[i].h) {
        desk_clip(c,strips[i]);
        draw_layers(c,s,order,desktop_capacity(s),1);
    }
    c->clip=clip;
    for(int y=0;y<b.h*2;y++) {
        uint32_t *out=c->pixels+(size_t)(2*b.y+y)*c->stride+2*b.x;
        if(w->scale==2) {
            const uint32_t *in=w->pixels+(size_t)(2*(b.y-body.y)+y)*2*w->width+2*(b.x-body.x);
            for(int x=0;x<b.w*2;x++)out[x]=in[x];
        } else {
            const uint32_t *in=w->pixels+(size_t)(b.y-body.y+y/2)*w->width+(b.x-body.x);
            for(int x=0;x<b.w;x++)out[2*x]=out[2*x+1]=in[x];
        }
    }
    c->pixel_writes+=(uint64_t)b.w*b.h*4;
    draw_overlays(c,s);
    return 1;
}

enum { CURSOR_GRID=17,CURSOR_CENTER=8 };
static const char arrow[][13]={
    "#",
    "##",
    "#.#",
    "#..#",
    "#...#",
    "#....#",
    "#.....#",
    "#......#",
    "#.......#",
    "#........#",
    "#.........#",
    "#......#####",
    "#...#..#",
    "#..##...#",
    "#.## #..#",
    "##   #...#",
    "#     #..#",
    "      #...#",
    "       ####",
};

static int cursor_scaled(int n,unsigned scale) {
    return (n*(int)scale+50)/100;
}

static struct desk_rect cursor_bounds(int x,int y,unsigned icon,unsigned scale,unsigned edges) {
    int centered=edges || icon==DESK_CURSOR_CROSSHAIR;
    int anchor=centered?cursor_scaled(CURSOR_CENTER,scale):0;
    if(centered)return (struct desk_rect){x-anchor,y-anchor,
        cursor_scaled(CURSOR_GRID,scale),cursor_scaled(CURSOR_GRID,scale)};
    int w=icon==DESK_CURSOR_TRIANGLE?8:(int)sizeof(arrow[0])-1;
    int h=icon==DESK_CURSOR_TRIANGLE?16:(int)(sizeof(arrow)/sizeof(arrow[0]));
    return (struct desk_rect){x,y,cursor_scaled(w,scale),cursor_scaled(h,scale)};
}

struct desk_rect desktop_cursor_bounds(const struct desktop_scene *s) {
    unsigned scale=s->cursor_scale?s->cursor_scale:DESK_CURSOR_SCALE_MIN;
    struct desk_rect r=cursor_bounds(s->cursor_x,s->cursor_y,s->cursor_icon,scale,s->cursor_shape);
    const struct desktop_bitmap *b=s->pointer_image;
    if(!b)return r;
    int x=s->cursor_x+b->x,y=s->cursor_y+b->y;
    int right=x+(int)b->width,bottom=y+(int)b->height;
    if(right<r.x+r.w)right=r.x+r.w;
    if(bottom<r.y+r.h)bottom=r.y+r.h;
    if(x<r.x)r.x=x;
    if(y<r.y)r.y=y;
    r.w=right-r.x;r.h=bottom-r.y;
    return r;
}

static void cursor_cell(struct desk_canvas *c,struct desk_rect bounds,unsigned scale,int x,int y,int fill) {
    int left=cursor_scaled(x,scale),top=cursor_scaled(y,scale);
    desk_fill(c,(struct desk_rect){bounds.x+left,bounds.y+top,
        cursor_scaled(x+1,scale)-left,cursor_scaled(y+1,scale)-top},
        fill?0xf0f1f3:0x252a30);
}

void desktop_cursor_draw(struct desk_canvas *c,int x,int y,unsigned icon,unsigned scale,unsigned edges) {
    if(!scale)scale=DESK_CURSOR_SCALE_MIN;
    struct desk_rect bounds=cursor_bounds(x,y,icon,scale,edges);
    struct desk_rect clip=desk_intersect(c->clip,bounds);
    if(clip.w<=0 || clip.h<=0)return;
    if(!edges && icon==DESK_CURSOR_TRIANGLE) {
        for(int row=0;row<16;row++)for(int col=0;col<=row/2;col++)
            cursor_cell(c,bounds,scale,col,row,col && row>1 && row<13);
        return;
    }
    if(!edges && icon!=DESK_CURSOR_CROSSHAIR) {
        for(unsigned row=0;row<sizeof(arrow)/sizeof(arrow[0]);row++)
            for(int col=0;arrow[row][col];col++)
                if(arrow[row][col]!=' ')cursor_cell(c,bounds,scale,col,row,arrow[row][col]=='.');
        return;
    }
    /* Center the targeting and resize cursors on the same input coordinate. */
    int horizontal=(edges&3)!=0,vertical=(edges&12)!=0;
    unsigned char mask[CURSOR_GRID][CURSOR_GRID]={{0}};
    for(int row=0;row<CURSOR_GRID;row++)for(int col=0;col<CURSOR_GRID;col++) {
        if(edges==DESK_SHAPE_TEXT) {
            mask[row][col]=(col==8 && row>=2 && row<=14) ||
                ((row==2 || row==14) && col>=5 && col<=11);
        } else if(edges==DESK_SHAPE_LINK) {
            mask[row][col]=(col>=6 && col<=7 && row>=2 && row<=12) ||
                (col>=8 && col<=13 && row>=7+(col-8)/2 && row<=12) ||
                (row>=10 && row<=14 && col>=row-7 && col<=12);
        } else if(edges==DESK_SHAPE_COPY) {
            mask[row][col]=(row>=6 && row<=14 && col>=6 && col<=14 &&
                (row==6 || row==14 || col==6 || col==14 || (row==10 && col>=8 && col<=12) ||
                 (col==10 && row>=8 && row<=12))) ||
                (col>=2 && col<=10 && row>=2 && row<=10 && (row==2 || col==2 || (row==10 && col<6) || (col==10 && row<6)));
        } else if(edges==DESK_SHAPE_MOVE) {
            int dx=col>8?col-8:8-col,dy=row>8?row-8:8-row;
            mask[row][col]=((!dx || !dy) && dx+dy<=6) || (dx+dy==6 && (dx>=4 || dy>=4));
        } else if(edges==DESK_SHAPE_FORBIDDEN) {
            int radius=(col-8)*(col-8)+(row-8)*(row-8);
            mask[row][col]=(radius>=28 && radius<=40) || (row==col && radius<36);
        } else if(!edges || edges==DESK_SHAPE_CROSS) {
            mask[row][col]=(row==8 && col>=2 && col<=14) || (col==8 && row>=2 && row<=14);
        } else if(horizontal && vertical) {
            int u=col,v=(edges==5 || edges==10)?row:16-row;
            mask[row][col]=(u>=2 && u<=14 && v>=2 && v<=14 &&
                ((u-v>=-1 && u-v<=1) || (u<=6 && v<=6 && (u<=3 || v<=3)) ||
                 (u>=10 && v>=10 && (u>=13 || v>=13))));
        } else {
            int u=horizontal?col:row,v=horizontal?row:col;
            int head=u<=6?u-2:14-u;
            mask[row][col]=(u>=2 && u<=14 && ((v>=7 && v<=9) ||
                ((u<=6 || u>=10) && v>=8-head && v<=8+head)));
        }
    }
    for(int row=1;row<CURSOR_GRID-1;row++)for(int col=1;col<CURSOR_GRID-1;col++) {
        int near=0;
        for(int yy=row-1;yy<=row+1;yy++)for(int xx=col-1;xx<=col+1;xx++)
            near|=mask[yy][xx];
        if(near)cursor_cell(c,bounds,scale,col,row,mask[row][col]);
    }
}
