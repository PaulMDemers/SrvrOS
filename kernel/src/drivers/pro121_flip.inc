/* Pro12,1 only. The inherited fence detiles the boot image for the CPU.
 * The second range has no fence, so write the same X layout explicitly.
 * Pixels never enter the translation tail. Only the spare needs a new CPU view. */
#include <srvros/intel_bdw_surface.h>
#include "pro121_tile.h"

enum { FLIP_WIDTH=2560, FLIP_HEIGHT=1600, FLIP_PITCH=10240, FLIP_SPARE=0x02200000,
       FLIP_WORDS=FLIP_WIDTH*FLIP_HEIGHT, FLIP_STRIP=16384 };
static struct {
    volatile uint32_t *image[2];
    uint32_t saved[2][FLIP_WORDS];
    struct bdw_damage damage;
    void (*service)(void *);
    void *argument;
    uint64_t frames,arms,latched,tiles,missed;
    unsigned front,step;
    bool active,registered,fault,restored;
} flip;

static bool flip_guard(void);
static bool flip_vectors(void);
static uint32_t flip_read(unsigned reg);
static void flip_arm(uint32_t surface);

static void flip_checkpoint(void (*service)(void *),void *arg) {
    flip.service=service;
    flip.argument=arg;
}
static void flip_service(void) {
    if(flip.service)flip.service(flip.argument);
}
static void flip_fence(void) { __asm__ volatile("mfence":::"memory"); }
static bool flip_fail(void) {
    /* No repaint, blind return arm, unmap or gate release after ambiguity. */
    flip.fault=true;
    return false;
}
static bool flip_live(unsigned slot) {
    unsigned base=slot?FLIP_SPARE:0;
    return !flip.fault && flip_guard() && (flip_read(0x7019c)&~8u)==base &&
           flip_read(0x701ac)==base && flip_read(0x701ac)==base;
}

/* Exactly one synchronous primary surface store. Never set the async bit.
 * Observe an advancing frame and two live reads. Wait past blanking into
 * active scan of the new image before reusing the previous one. Hold two
 * additional refreshes on the initial round trip and on handback. Leave
 * firmware interrupt masks, enables and existing pending events alone. */
static bool flip_switch(bool hold) {
    unsigned target=flip.front^1;
    uint32_t surface=target?FLIP_SPARE:0;
    flip_fence();
    if(!flip_vectors() || !flip_live(flip.front))return flip_fail();
    uint64_t start=timer_monotonic_us(),previous=start;
    uint32_t frame=flip_read(0x70040),latch=0;
    bool seen=false;
    if(!start || start==UINT64_MAX)return flip_fail();
    flip.arms++;
    flip_arm(surface);
    flip_fence();
    if((flip_read(0x7019c)&~8u)!=surface)return flip_fail();
    for(unsigned i=0;i<1000;i++) {
        uint64_t at=timer_monotonic_us();
        if(at<previous || at-start>120000 || !flip_guard())return flip_fail();
        previous=at;
        uint32_t a=flip_read(0x70040);
        uint32_t live=flip_read(0x701ac),line=flip_read(0x70000);
        uint32_t again=flip_read(0x701ac),b=flip_read(0x70040);
        if(b-frame>8 || b-a>1 || line>=1646 || (flip_read(0x7019c)&~8u)!=surface ||
           (live && live!=FLIP_SPARE) || (again && again!=FLIP_SPARE) ||
           (live==surface && again!=surface) || (seen && live!=surface))return flip_fail();
        if(a==b && b!=frame && live==surface && again==surface) {
            if(!seen) { seen=true;latch=b; }
            if((!hold || b-latch>=2) && line>=32 && line<1600 && flip_live(target)) {
                flip.front=target;
                flip.latched++;
                if(!hold)flip.missed+=b-frame-1;
                return true;
            }
        }
        flip_service();
        if(!timer_delay_us(150))return flip_fail();
    }
    return flip_fail();
}

/* Read at startup and verify after restoration. Split slow aperture reads
 * into bounded blocks and run USB/input service between them. */
enum flip_copy { FLIP_SAVE, FLIP_RESTORE, FLIP_VERIFY };
static bool flip_copy_image(unsigned slot,enum flip_copy operation) {
    if((operation==FLIP_RESTORE && flip.front==slot) || !flip_vectors())return flip_fail();
    volatile uint32_t *image=flip.image[slot];
    uint32_t *saved=flip.saved[slot];
    flip_fence();
    for(unsigned i=0;i<FLIP_WORDS;i+=FLIP_STRIP) {
        if(!flip_live(flip.front))return flip_fail();
        if(operation==FLIP_SAVE) {
            for(unsigned j=i;j<i+FLIP_STRIP;j++)saved[j]=image[j];
        } else if(operation==FLIP_RESTORE) {
            for(unsigned j=i;j<i+FLIP_STRIP;j++)image[j]=saved[j];
        } else {
            for(unsigned j=i;j<i+FLIP_STRIP;j++)if(image[j]!=saved[j])return flip_fail();
        }
        flip_service();
    }
    flip_fence();
    return flip_live(flip.front) || flip_fail();
}
_Static_assert(FLIP_WORDS%FLIP_STRIP==0,"whole transfer blocks");

static void flip_damage(uint32_t x,uint32_t y,uint32_t w,uint32_t h) {
    if(flip.active && !bdw_damage_add(&flip.damage,BDW_PANEL_PRO121,x,y,w,h))flip_fail();
}
static bool flip_draw(const uint32_t *pixels) {
    unsigned back=flip.front^1;
    if(!pixels || !flip_vectors())return flip_fail();
    for(unsigned row=0;row<FLIP_HEIGHT/8;row++) {
        uint32_t bits=flip.damage.bits[back][row];
        if(!bits)continue;
        if(bits>>20 || !flip_live(flip.front))return flip_fail();
        for(unsigned col=0;col<20;col++)if(bits&(1u<<col)) {
            unsigned x=128*col,y=8*row;
            unsigned linear=y*FLIP_WIDTH+x;
            unsigned dest=back?pro121_tile_word(x,y):linear;
            volatile uint32_t *d=flip.image[back]+dest;
            const uint32_t *s=pixels+linear;
            for(unsigned line=0;line<8;line++)
                for(unsigned i=0;i<128;i++)
                    d[line*(back?128:FLIP_WIDTH)+i]=s[line*FLIP_WIDTH+i];
            ++flip.tiles;
        }
        flip.damage.bits[back][row]=0;
        flip_service();
    }
    return true;
}
static bool flip_available(void) { return flip.registered && !flip.fault; }
static bool flip_active(void) { return flip.active; }

static bool flip_begin(void) {
    if(!flip_available() || flip.active || flip.arms || !flip_live(0))return flip_fail();
    flip.active=true;
    flip.step=10;
    if(!flip_copy_image(0,FLIP_SAVE) || !flip_copy_image(1,FLIP_SAVE))return false;
    /* Reversible first trip with identical content. The boot image stays
     * untouched until both directions have latched and retired. */
    flip.step=11;
    flip_damage(0,0,FLIP_WIDTH,FLIP_HEIGHT);
    if(!flip_draw(flip.saved[0]) || !flip_switch(true) || !flip_switch(true))return false;
    flip_damage(0,0,FLIP_WIDTH,FLIP_HEIGHT);
    flip.step=12;
    return true;
}
static bool flip_frame(const void *pixels,uint64_t pitch) {
    if(!flip.active || flip.fault || pitch!=FLIP_PITCH)return flip_fail();
    if(!flip_draw(pixels) || !flip_switch(false))return false;
    ++flip.frames;
    return true;
}
static bool flip_end(void) {
    if(!flip.active || flip.fault || !flip_live(flip.front))return flip_fail();
    flip.step=13;
    /* Show the saved console on the spare before restoring base zero.
     * Never expose a stale desktop frame on the way out. */
    if(!flip.front && flip.frames) {
        flip_damage(0,0,FLIP_WIDTH,FLIP_HEIGHT);
        if(!flip_draw(flip.saved[0]) || !flip_switch(true))return false;
    }
    if(flip.front && (!flip_copy_image(0,FLIP_RESTORE) || !flip_copy_image(0,FLIP_VERIFY) ||
                      !flip_switch(true)))return false;
    flip.step=14;
    if(!flip_copy_image(1,FLIP_RESTORE) || !flip_copy_image(1,FLIP_VERIFY) ||
       !flip_vectors() || !flip_live(0))return flip_fail();
    flip.active=false;
    flip.restored=true;
    return true;
}
