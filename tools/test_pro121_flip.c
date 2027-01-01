/* Production presenter with scripted Pipe A registers. Only a retired
 * surface is writable. Inaccessible pages stand in for translation tails. */
#define _GNU_SOURCE
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>

static uint64_t timer_monotonic_us(void);
static bool timer_delay_us(uint64_t us);
#include "../kernel/src/drivers/pro121_flip.inc"

enum { BYTES=FLIP_WORDS*4, GUARD=160*4096 };
_Static_assert(FLIP_WIDTH==2560 && FLIP_HEIGHT==1600 && FLIP_PITCH==10240 &&
               FLIP_SPARE==0x02200000 && BYTES==4000*4096,"Pro panel geometry");
static uint32_t *view[2],original[2][FLIP_WORDS],pixels[FLIP_WORDS];
enum injection {
    NORMAL, POST_LOST, LIVE_STUCK, FRAME_STUCK, REVERSE_LIVE, CLOCK_BACK,
    DELAY_FAIL, INVALID_LINE, OWNER_LOST, VECTOR_LOST, CORRUPT_RESTORE
};
static struct {
    uint64_t time;
    uint32_t programmed,live,frame,line;
    unsigned arms,services,ticks,retired;
    enum injection inject;
    bool pending,hold,owner,vectors;
} pipe_a;

static void protect(unsigned slot,bool writable) {
    assert(!mprotect(view[slot],BYTES,PROT_READ|(writable?PROT_WRITE:0)));
}

/* Inverse layout, independent of the driver's address calculation. */
static void compare_image(unsigned slot,const uint32_t *expected) {
    if(!slot) {
        assert(!memcmp(view[0],expected,BYTES));
        return;
    }
    for(unsigned tile=0;tile<4000;tile++) {
        unsigned left=(tile%20)*128,top=(tile/20)*8;
        for(unsigned row=0;row<8;row++)
            assert(!memcmp(view[1]+tile*1024+row*128,
                           expected+(top+row)*2560+left,512));
    }
}

static bool flip_guard(void) { return pipe_a.owner; }
static bool flip_vectors(void) { return flip_guard() && pipe_a.vectors; }
static uint64_t timer_monotonic_us(void) { return pipe_a.time; }
static uint32_t flip_read(unsigned reg) {
    assert(pipe_a.owner);
    switch(reg) {
    case 0x7019c: return pipe_a.programmed|8u;
    case 0x701ac: return pipe_a.live;
    case 0x70040: return pipe_a.frame;
    case 0x70000: return pipe_a.line;
    default: assert(false); return 0;
    }
}
static void flip_arm(uint32_t surface) {
    assert(flip_vectors() && !pipe_a.pending);
    assert(surface==(pipe_a.live?0:FLIP_SPARE));
    assert(flip.front==!!pipe_a.live && flip.arms==pipe_a.arms+1);
    protect(!!surface,false);
    pipe_a.pending=true;
    pipe_a.ticks=0;
    ++pipe_a.arms;
    if(pipe_a.arms<=2) {
        compare_image(0,original[0]);
        compare_image(1,original[0]);
    }
    if(pipe_a.inject!=POST_LOST)pipe_a.programmed=surface;
}

/* Advance through blank, the first few lines and then active display.
 * Entry and handback require two extra complete frame increments. */
static bool timer_delay_us(uint64_t us) {
    assert(pipe_a.pending && us);
    if(pipe_a.inject==DELAY_FAIL)return false;
    if(pipe_a.inject==CLOCK_BACK) { --pipe_a.time;return true; }
    pipe_a.time+=us;
    unsigned phase=pipe_a.ticks++%3;
    pipe_a.line=phase==0?1620:phase==1?4:200;
    if(pipe_a.inject==INVALID_LINE)pipe_a.line=1646;
    if(!phase) {
        if(pipe_a.inject!=FRAME_STUCK)++pipe_a.frame;
        if(pipe_a.inject!=LIVE_STUCK)pipe_a.live=pipe_a.programmed;
    }
    if(pipe_a.inject==REVERSE_LIVE && phase==1)pipe_a.live^=FLIP_SPARE;
    if(pipe_a.inject==NORMAL && pipe_a.ticks==(pipe_a.hold?9u:3u)) {
        assert(pipe_a.live==pipe_a.programmed);
        pipe_a.pending=false;
        protect(!pipe_a.live,true);
        ++pipe_a.retired;
    }
    return true;
}

static void checkpoint(void *arg) {
    assert(arg==&pipe_a);
    ++pipe_a.services;
    if(pipe_a.inject==OWNER_LOST)pipe_a.owner=false;
    if(pipe_a.inject==VECTOR_LOST)pipe_a.vectors=false;
    if(pipe_a.inject==CORRUPT_RESTORE) {
        assert(pipe_a.live==FLIP_SPARE && !pipe_a.pending);
        view[0][0]^=1;
        pipe_a.inject=NORMAL;
    }
}

static void reset(void) {
    memset(&flip,0,sizeof(flip));
    memset(&pipe_a,0,sizeof(pipe_a));
    pipe_a.owner=pipe_a.vectors=pipe_a.hold=true;
    pipe_a.time=1000;
    pipe_a.frame=UINT32_MAX;
    pipe_a.line=200;
    for(unsigned i=0;i<2;i++) {
        protect(i,true);
        memcpy(view[i],original[i],BYTES);
        flip.image[i]=view[i];
    }
    protect(0,false);
    flip.registered=true;
    flip_checkpoint(checkpoint,&pipe_a);
    assert(flip_available() && !flip_active());
}

static void begin(void) {
    reset();
    assert(flip_begin() && flip_active() && !flip.front);
    assert(pipe_a.services && pipe_a.arms==2 && pipe_a.retired==2);
    assert(pipe_a.frame==5 && !pipe_a.pending && !pipe_a.live);
    assert(!memcmp(flip.saved,original,sizeof(original)));
    pipe_a.hold=false;
}
static void change(unsigned x,unsigned y,unsigned w,unsigned h) {
    flip_damage(x,y,w,h);
    if(w>FLIP_WIDTH-x)w=FLIP_WIDTH-x;
    if(h>FLIP_HEIGHT-y)h=FLIP_HEIGHT-y;
    for(unsigned r=y;r<y+h;r++)for(unsigned c=x;c<x+w;c++)
        pixels[r*FLIP_WIDTH+c]^=0x00c5d7f9u;
}
static void frame(void) {
    assert(flip_frame(pixels,FLIP_PITCH));
    assert(!pipe_a.pending && pipe_a.retired==pipe_a.arms);
    assert(flip.latched==pipe_a.retired && flip.front==!!pipe_a.live);
    compare_image(flip.front,pixels);
}
static void run(unsigned count) {
    begin();
    for(unsigned i=0;i<FLIP_WORDS;i++)pixels[i]=i%3?i*17u:0;
    const unsigned tiles[]={4000,4000,7,5,1,0};
    for(unsigned n=0;n<count;n++) {
        uint64_t before=flip.tiles;
        switch(n) {
        case 0: break; /* Initial dirty state must include black pixels. */
        case 1: change(127,7,2,2);break;
        case 2:
            change(0,0,1,1);
            change(2559,0,2,1);
            change(0,1599,1,2);
            change(2559,1599,UINT32_MAX,UINT32_MAX);
            break;
        case 3: change(1400,904,1,1);break;
        default: break; /* Unchanged submissions must never expose stale tiles. */
        }
        frame();
        assert(flip.front==((n+1)&1) && flip.frames==n+1);
        assert(flip.tiles-before==tiles[n]);
    }
    unsigned expected=pipe_a.arms+(flip.front?1:count?2:0);
    pipe_a.hold=true;
    assert(flip_end() && !flip_active() && flip.restored && !flip.fault);
    assert(!pipe_a.live && !pipe_a.pending && pipe_a.retired==expected);
    assert(flip.arms==expected && flip.latched==expected);
    for(unsigned i=0;i<2;i++)assert(!memcmp(view[i],original[i],BYTES));
    flip_checkpoint(NULL,NULL);
}

static void retained(void) {
    assert(flip.fault && !flip_available() && !flip.restored);
    unsigned arms=pipe_a.arms;
    protect(0,false);
    protect(1,false);
    assert(!flip_frame(pixels,FLIP_PITCH) && !flip_end() && !flip_begin());
    assert(arms==pipe_a.arms && flip.arms==arms);
}
static void failures(void) {
    for(enum injection err=POST_LOST;err<=INVALID_LINE;err++) {
        reset();
        pipe_a.inject=err;
        assert(!flip_begin() && pipe_a.arms==1 && !flip.latched && !flip.front);
        compare_image(0,original[0]);
        retained();
    }
    for(enum injection err=OWNER_LOST;err<=VECTOR_LOST;err++) {
        begin();
        pipe_a.inject=err;
        assert(!flip_frame(pixels,FLIP_PITCH) && pipe_a.arms==2);
        compare_image(0,original[0]);
        retained();
    }
    begin();
    flip_damage(2560,0,1,1);
    retained();
    begin();
    assert(!flip_frame(pixels,FLIP_PITCH-4));
    retained();
    begin();
    frame();
    pipe_a.inject=CORRUPT_RESTORE;
    pipe_a.hold=true;
    assert(!flip_end() && pipe_a.arms==3 && pipe_a.live==FLIP_SPARE);
    retained();
    begin();
    frame();
    pipe_a.inject=LIVE_STUCK;
    pipe_a.hold=true;
    assert(!flip_end() && pipe_a.arms==4 && pipe_a.live==FLIP_SPARE);
    retained();
}

int main(void) {
    for(unsigned i=0;i<2;i++) {
        uint8_t *p=mmap(NULL,BYTES+2*GUARD,PROT_NONE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
        assert(p!=MAP_FAILED);
        view[i]=(uint32_t *)(p+GUARD);
        for(unsigned k=0;k<FLIP_WORDS;k++)original[i][k]=(i?0x9ad40000u:0x12340000u)^k;
    }
    run(0);run(1);run(3);run(4);run(6);
    failures();
    for(unsigned i=0;i<2;i++)assert(!munmap((uint8_t *)view[i]-GUARD,BYTES+2*GUARD));
    puts("pro121-flip: PASS live write exclusion, X tiles, damage, latch, restore and fault retention");
    return 0;
}
