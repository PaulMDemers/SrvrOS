/* Diagnostic-only, built with the kernel ABI. No processes, user pointers,
 * filesystem, dynamic allocation or device access in the scene renderer. */
#include "pro112_composite.h"
#include "../../userspace/deskd/scene.h"
#include <string.h>
#include <stdio.h>

enum { DOC_W=512, DOC_H=768 };
static uint32_t document[DOC_H][DOC_W];
static struct desktop_scene scene;
static struct desk_rect prior[2];
static unsigned sequence;
static bool unsupported;
uint32_t c112_pixels[2][C112_H][C112_W];

/* Unused UI paths (calendar, notifications) require a formatter. Reject
 * their use rather than bringing userspace stdio into the boot root. */
int c112_no_format(char *dst,size_t size,const char *format,...) {
    (void)format;
    if (size) dst[0]=0;
    unsupported=true;
    return -1;
}

static bool compose(unsigned frame,struct c112_damage *damage) {
    unsigned slot=frame&1;
    struct desk_rect r={128,248,356,300};
    int step=frame<100 ? (int)frame : 99;
    if (!desktop_window_drag(C112_W,C112_H,r,128+step*7,248,&r)) return false;
    if (frame>=100 && frame<200) {
        int grow=frame<=149 ? (int)frame-99 : 199-(int)frame;
        if (!desktop_window_resize(C112_W,C112_H,r,DESKTOP_RESIZE_RIGHT|DESKTOP_RESIZE_BOTTOM,
                                   grow*3,grow*2,&r)) return false;
    }
    unsigned scroll=frame<200 ? 0 : (frame-199)*4;
    if (r.x<0 || r.y<0 || r.w<282 || r.h<285 || r.w>DOC_W+2 || r.h>DOC_H+45-(int)scroll ||
        r.x>C112_W-r.w-32 || r.y>C112_H-r.h-32) return false;
    scene.windows[1]=(struct desktop_window){.frame=r,.title="Text",.visible=1,.z=2,
        .width=DOC_W,.height=DOC_H-(int)scroll,.pixels=document[scroll]};
    bool resize=frame>=100 && frame<200;
    scene.cursor_x=r.x+(resize ? r.w : 156);
    scene.cursor_y=r.y+(resize ? r.h : frame>=200 ? 128 : 22);

    /* Damage is relative to the last use of this back buffer. Include
     * occluded content, window shadow and both positions of the cursor. */
    struct desk_rect old=prior[slot];
    int l=r.x<old.x ? r.x : old.x, t=r.y<old.y ? r.y : old.y;
    int right=r.x+r.w, bottom=r.y+r.h;
    if (right<old.x+old.w) right=old.x+old.w;
    if (bottom<old.y+old.h) bottom=old.y+old.h;
    l&=~7;
    right=(right+32+7)&~7;
    bottom+=32;
    if (frame<2) { l=t=0; right=C112_W; bottom=C112_H; }
    if (l<0 || t<0 || l>=right || t>=bottom || right>C112_W || bottom>C112_H) return false;
    struct desk_canvas canvas;
    if (desk_canvas_init(&canvas,&c112_pixels[slot][0][0],C112_W,C112_H,C112_W)) return false;
    desk_clip(&canvas,(struct desk_rect){l,t,right-l,bottom-t});
    desktop_draw(&canvas,&scene);
    if (unsupported || !canvas.pixel_writes) return false;
    prior[slot]=r;
    *damage=(struct c112_damage){l,t,right,bottom};
    return true;
}

bool c112_init(void) {
    sequence=0;
    unsupported=false;
    memset(&scene,0,sizeof(scene));
    scene.capacity=2;
    scene.focus=1;
    strcpy(scene.notice,"SrvrOS   /   Automatic display test     Drag     Resize     Scroll");
    desk_theme_configure_style(&scene.theme,0,0,0,16);
    desk_menu_init(&scene.menu);
    desk_popup_init(&scene.context);
    struct desk_canvas c;
    if (desk_canvas_init(&c,&document[0][0],DOC_W,DOC_H,DOC_W)) return false;
    desk_fill(&c,(struct desk_rect){0,0,DOC_W,DOC_H},0xfafafa);
    for (int y=0;y<DOC_H;y+=32) {
        unsigned i=(unsigned)y/32;
        desk_fill(&c,(struct desk_rect){0,y,8,32},i%2 ? 0x278589 : 0xdb6427);
        desk_text(&c,&desk_font_16,24,y+8,i%3==0 ? "SrvrOS desktop" :
            i%3==1 ? "Retina display test" : "Two alternating surfaces",0x1a3749);
    }
    scene.windows[0]=(struct desktop_window){.frame={458,156,508,452},.title="Reference",
        .visible=1,.z=1,.width=DOC_W,.height=DOC_H,.pixels=document[0]};
    struct c112_damage damage;
    /* Prepare and verify both complete images before any GGTT writes. */
    return compose(0,&damage) && compose(1,&damage);
}

bool c112_render(unsigned frame,struct c112_damage *damage) {
    if (!damage || frame!=sequence || frame>=C112_FRAMES) return false;
    *damage=(struct c112_damage){0};
    if (frame>=2 && !compose(frame,damage)) return false;
    sequence++;
    return true;
}

#ifdef C112_HOST
#include <assert.h>
void c112_check_full(const uint64_t *slot) {
    struct c112_damage d;
    if (sequence<=2) assert(compose(sequence-1,&d));
    static uint32_t full[C112_H][C112_W];
    struct desk_canvas c;
    assert(!desk_canvas_init(&c,&full[0][0],C112_W,C112_H,C112_W));
    int order[2];
    desktop_stack(&scene,order);
    desktop_draw_ordered(&c,&scene,order,0);
    for (unsigned y=0;y<1800;y++) for (unsigned x=0;x<2944;x+=2) {
        unsigned off=(y&~7u)*2944+(x&~127u)*8+(y&7)*128+(x&127);
        uint32_t pixel=x<2880 ? full[y/2][x/2] : 0;
        assert(slot[off/2]==pixel*0x100000001ull);
    }
}
#endif
