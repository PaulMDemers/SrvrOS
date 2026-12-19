/* Private Retina CPU presenter. The firmware front never changes address.
 * No MMIO register programming, GGTT writes or DMA publication. */
#include <limine.h>
#include <stddef.h>
#include <srvros/console.h>
#include <srvros/display_access.h>
#include <srvros/display_present.h>
#include <srvros/pro112_surface.h>
#include <srvros/pci.h>
#include <srvros/vmm.h>

extern void *pro112_shadow_memory(void);
enum { WIDTH=2880, HEIGHT=1800, STRIDE=11776/4, TW=128, TH=8,
       COLS=(WIDTH+TW-1)/TW, ROWS=HEIGHT/TH };
_Static_assert(COLS<=32 && HEIGHT%TH==0,"damage mask geometry");
static struct {
    struct display_access_token token;
    volatile uint32_t *ram,*front;
    uint32_t dirty[ROWS];
    uint64_t begins,ends,frames,tiles,pixels,full,comparisons,faults;
    bool ready,active,first;
    void (*checkpoint)(void *);
    void *arg;
} shadow;

static bool prepare(uint64_t pa,uint32_t w,uint32_t h) {
    return pa==0x90000000 && w==WIDTH && h==HEIGHT && shadow.front && shadow.ram;
}
static bool available(void) { return shadow.ready; }
static bool running(void) { return shadow.active; }
static void set_checkpoint(void (*fn)(void *),void *arg) {
    shadow.checkpoint=fn;
    shadow.arg=fn ? arg : NULL;
}
/* Same 128x8 staging damage as Air7,2 and Pro8,1. One destination,
 * with a partial right column and independent CPU pitch. */
static void damage(uint32_t x,uint32_t y,uint32_t w,uint32_t h) {
    if (!shadow.active || !w || !h || x>=WIDTH || y>=HEIGHT || w>WIDTH-x || h>HEIGHT-y) return;
    uint32_t bits=0;
    for (unsigned i=x/TW;i<=(x+w-1)/TW;i++) bits|=1u<<i;
    for (unsigned row=y/TH;row<=(y+h-1)/TH;row++) shadow.dirty[row]|=bits;
}
static bool begin(void) {
    if (!available() || running() || !display_access_pinned(&shadow.token)) return false;
    shadow.active=true;
    shadow.begins++;shadow.first=true;
    damage(0,0,WIDTH,HEIGHT);
    return true;
}
static bool mismatch(void) {
    shadow.faults++;
    return false;
}
static bool frame(const void *pixels,uint64_t pitch) {
    if (!pixels || pitch!=WIDTH*4 || !shadow.active || !shadow.ready ||
        !display_access_pinned(&shadow.token)) return mismatch();
    const uint32_t *src=pixels;
    /* Check all visible pixels on entry and periodically to catch missed
     * damage. Every copied pixel is independently read back on every frame. */
    bool full=shadow.first || !(shadow.frames%32);
    for (unsigned row=0;row<ROWS;row++) {
        uint32_t pending=shadow.dirty[row];
        if (!pending && !full) continue;
        if (shadow.checkpoint) shadow.checkpoint(shadow.arg);
        if (!display_access_pinned(&shadow.token)) return mismatch();
        for (unsigned col=0;col<COLS;col++) {
            bool changed=(pending&(1u<<col))!=0;
            if (!changed && !full) continue;
            unsigned left=col*TW, right=left+TW<WIDTH ? left+TW : WIDTH;
            for (unsigned y=row*TH;y<(row+1)*TH;y++) {
                const uint32_t *s=src+y*WIDTH;
                volatile uint32_t *d=shadow.ram+y*STRIDE;
                if (changed) for (unsigned x=left;x<right;x++) d[x]=s[x];
                for (unsigned x=left;x<right;x++) if (d[x]!=s[x]) return mismatch();
                shadow.comparisons+=right-left;
                if (changed) {
                    /* Only normal desktop content reaches inherited scanout.
                     * Do not expose the test pattern or either row's padding. */
                    volatile uint32_t *out=shadow.front+y*STRIDE;
                    for (unsigned x=left;x<right;x++) out[x]=s[x];
                    shadow.pixels+=right-left;
                }
            }
            if (changed) shadow.tiles++;
        }
        shadow.dirty[row]=0;
    }
    __asm__ volatile("sfence" ::: "memory");
    shadow.frames++;shadow.first=false;
    shadow.full+=full;
    return true;
}
static bool end(void) {
    if (!shadow.active || !display_access_pinned(&shadow.token)) return false;
    shadow.active=false;
    shadow.ends++;
    return true;
}
static const struct display_present_backend presenter={
    .prepare=prepare,.available=available,.active=running,.begin=begin,
    .damage=damage,.frame=frame,.end=end,.set_checkpoint=set_checkpoint
};

void pro112_shadow_start(struct limine_framebuffer_response *r) {
    struct limine_framebuffer *fb=r && r->framebuffer_count==1 && r->framebuffers ? r->framebuffers[0] : NULL;
    if (!fb || shadow.ready) return;
    struct pro112_surface surface;
    pro112_surface_check(pci_find_by_class(3,0),fb,vmm_virt_to_phys,&surface);
    if (surface.pages!=5175 || surface.offset) return;
    shadow.ram=pro112_shadow_memory();
    if (!shadow.ram) return;
    shadow.front=fb->address;
    shadow.ready=display_present_prepare_session(fb,&presenter,0x1120d26,&shadow.token);
    console_printf("pro112-shadow: ready=%u width=2880 height=1800 pitch=11776 gpu_writes=0\n",
        (uint64_t)shadow.ready);
}
bool pro112_shadow_stop(void) {
    if (!shadow.ram) return true;
    bool idle=!shadow.active && !shadow.token.epoch && !shadow.checkpoint &&
        !shadow.arg && display_present_handoff_idle();
    console_printf("pro112-shadow-end: begins=%u ends=%u frames=%u full=%u tiles=%u pixels=%u compared=%u faults=%u idle=%u\n",
        shadow.begins,shadow.ends,shadow.frames,shadow.full,shadow.tiles,shadow.pixels,
        shadow.comparisons,shadow.faults,(uint64_t)idle);
    if (!idle) return false;
    shadow.ready=false;
    shadow.ram=shadow.front=NULL;
    return true;
}
