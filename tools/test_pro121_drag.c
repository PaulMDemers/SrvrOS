/* RAM-only drag replay. Feed the actual damage merger and cost planner.
 * The client pixels are synthetic. Never read a framebuffer or issue a blit. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../userspace/deskd/pro121_partial.h"
#include "../userspace/deskd/scene.h"

enum { WIDTH=1280,HEIGHT=800,STRIDE=2560,CLIENT_W=760,CLIENT_H=540 };
static uint32_t client[CLIENT_W*CLIENT_H*4];
static uint32_t before[1600][STRIDE],after[1600][STRIDE],trial[1600][STRIDE];

static void render(struct desktop_scene *s,uint32_t *pixels) {
    struct desk_canvas c;
    assert(!desk_canvas_init_scaled(&c,pixels,WIDTH,HEIGHT,STRIDE,2));
    desktop_draw(&c,s);
}
static void damage(struct desktop_scene *s,struct desk_damage *d) {
    struct desk_rect r=s->windows[0].frame;
    r.w+=6;r.h+=8;
    desk_damage_add(d,r);
    desk_damage_add(d,desktop_cursor_bounds(s));
}
static void upload(struct desk_rect r) {
    assert(r.x>=0 && r.y>=0 && r.x+r.w<=WIDTH && r.y+r.h<=HEIGHT);
    for(int y=2*r.y;y<2*(r.y+r.h);y++)
        memcpy(trial[y]+2*r.x,after[y]+2*r.x,8*r.w);
}
static struct pro121_plan plan(struct desk_damage *d,unsigned line) {
    struct pro121_sample sample={1,100,105,line,true};
    return pro121_plan_damage(d,2,1,sample,50,10000,false);
}
static void replay(const char *name,int width,int height,int dx,int dy,int dense) {
    struct desktop_scene s={.focus=0,.cursor_x=300,.cursor_y=82};
    assert(!desk_theme_configure_style(&s.theme,0,1,2,16));
    s.windows[0]=(struct desktop_window){.frame={32,64,width+2,height+45},
        .pixels=client,.width=width,.height=height,.scale=2,.visible=1,.title="Help"};
    for(int y=0;y<2*height;y++)for(int x=0;x<2*width;x++)
        client[y*2*width+x]=dense?((x*97u+y*997u)&0xffffff):
            (x>40 && x<width && y%44<16 && x%13<7?0x111111:0xfefefe);
    struct desk_damage d;
    desk_damage_init(&d,WIDTH,HEIGHT);
    render(&s,*before);
    damage(&s,&d);
    s.windows[0].frame.x+=dx;s.windows[0].frame.y+=dy;
    s.cursor_x+=dx;s.cursor_y+=dy;
    damage(&s,&d);
    assert(d.count==1);
    render(&s,*after);
    struct desk_rect r=d.rects[0];
    assert(r.w==width+8+dx && r.h==height+53+dy);
    /* Updating just the exposed and leading edges loses moved interior pixels. */
    memcpy(trial,before,sizeof(trial));
    upload((struct desk_rect){r.x,r.y,dx,r.h});
    upload((struct desk_rect){r.x+r.w-dx,r.y,dx,r.h});
    unsigned stale=0;
    for(int y=0;y<1600;y++)for(int x=0;x<STRIDE;x++)stale+=trial[y][x]!=after[y][x];
    assert(stale>0);
    unsigned fits=0,retries=0;
    for(unsigned line=0;line<PRO121_LINES;line++) {
        enum pro121_action action=plan(&d,line).action;
        fits+=action==PRO121_FITS; retries+=action==PRO121_RETRY;
    }
    printf("%s %d %d %d %d %u %u %u\n",name,r.x,r.y,r.w,r.h,stale,fits,retries);
    for(unsigned bands=1;bands<=16;bands*=2) {
        struct desk_damage pieces;
        desk_damage_init(&pieces,WIDTH,HEIGHT);
        memcpy(trial,before,sizeof(trial));
        struct pro121_plan p={0};
        printf("%u",bands);
        for(unsigned i=0;i<bands;i++) {
            int first=r.y+r.h*i/bands,end=r.y+r.h*(i+1)/bands;
            struct desk_rect part={r.x,first,r.w,end-first};
            /* Partition after merging. Re-insertion would coalesce adjacent rows. */
            pieces.rects[pieces.count++]=part;
            p=plan(&pieces,0);
            upload(part);
            printf(" %d:%u",first*2&~7,p.cost_us);
        }
        assert(p.bytes==(uint64_t)r.w*r.h*16);
        assert(!memcmp(trial,after,sizeof(trial)));
        putchar('\n');
    }
}
int main(void) {
    replay("help",760,540,16,0,1);
    replay("text",760,540,16,0,0);
    replay("wider",760,540,32,0,1);
    replay("diagonal",760,540,32,12,1);
    replay("narrow",380,540,16,0,1);
    replay("short",760,270,16,0,1);
    replay("small",380,270,16,0,1);
}
