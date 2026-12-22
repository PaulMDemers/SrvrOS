/* Exercise the real broker and Air X-tile packer with simulated display I/O. */
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#define SRVROS_SERVICE_WINDOW_HOST_TEST
#include "../kernel/src/display_present.c"
#include "../kernel/src/drivers/air61_present.h"

static struct air61_pair pair;
static uint32_t image[2][AIR_PADDED], console_pixels[AIR_PADDED];
static enum air61_image live=AIR61_INHERITED;
static unsigned stores, frees, borrows;
static bool fail_latch, irq=true;
static uint64_t root=23;
uint64_t service_window_test_irq_save(void) { bool prev=irq; irq=false; return prev?512:0; }
void service_window_test_irq_restore(uint64_t f) { irq=!!(f&512); }
bool scheduler_io_begin(void) { return false; }
void scheduler_io_end(void) { abort(); }
void scheduler_io_checkpoint(void) { abort(); }
uint64_t vmm_current_address_space(void) { return root; }
uint64_t vmm_kernel_address_space(void) { return 11; }
void vmm_switch_address_space(uint64_t r) { assert(!irq); root=r; }
#include "test_root_scope.inc"
bool vmm_virt_to_phys(uint64_t v,uint64_t *p) {
    assert(v==(uintptr_t)console_pixels); *p=0xa0000000; return true;
}
void console_set_graphics_framebuffer(struct limine_framebuffer *fb) { (void)fb; abort(); }
uint64_t pmm_alloc_frames_tagged(uint64_t n,enum pmm_frame_tag t) {
    assert(t==PMM_FRAME_GENERAL); return (uintptr_t)calloc(n,4096);
}
void *pmm_phys_to_virt(uint64_t pa) { return (void *)(uintptr_t)pa; }
void pmm_free_frame_range(uint64_t pa,uint64_t n) {
    assert(n && live==AIR61_INHERITED); frees++; free((void *)(uintptr_t)pa);
}

static uint32_t *inactive(enum air61_image from,enum air61_image to) {
    assert(!irq && root==11 && !display_access_allowed());
    assert(from==live && to!=live && to<AIR61_INHERITED);
    borrows++;
    return image[to];
}
static bool present(enum air61_image from,enum air61_image to) {
    assert(!irq && root==11 && from==live && to!=live);
    stores++;
    if (fail_latch) return false;
    live=to;
    return true;
}
static const struct air61_provider io={inactive,present};
static bool prepare(uint64_t address,uint32_t w,uint32_t h) {
    return address==0xa0000000 && w==AIR_WIDTH && h==AIR_HEIGHT;
}
static bool ready(void) { return !pair.failed; }
static bool running(void) { return pair.active; }
static bool begin(void) { return air61_pair_begin(&pair); }
static bool frame(const void *src,uint64_t pitch) {
    assert(src!=console_pixels && pitch==5464);
    return air61_pair_frame(&pair,&io,src,pitch);
}
static bool end(void) { return air61_pair_end(&pair,&io); }
static void damage(uint32_t x,uint32_t y,uint32_t w,uint32_t h) {
    assert(air61_damage(&pair.tiles,x,y,w,h));
}
static const struct display_present_backend air={
    .prepare=prepare,.available=ready,.active=running,.begin=begin,
    .frame=frame,.end=end,.damage=damage
};
static void verify(uint32_t *src) {
    assert(live<AIR61_INHERITED && root==23);
    for (unsigned y=0;y<AIR_HEIGHT;y++) for (unsigned x=0;x<AIR_STRIDE;x++) {
        unsigned offset=(y/8*11+x/128)*1024+y%8*128+x%128;
        assert(image[live][offset]==(x<AIR_WIDTH?src[y*AIR_WIDTH+x]:0));
    }
}
int main(void) {
    struct limine_framebuffer fb={.address=console_pixels,.width=1366,.height=768,.pitch=5632,
        .bpp=32,.memory_model=LIMINE_FRAMEBUFFER_RGB,.red_mask_size=8,.red_mask_shift=16,
        .green_mask_size=8,.green_mask_shift=8,.blue_mask_size=8};
    struct display_access_token token;
    assert(display_access_acquire(61,&token) && display_access_pin(&token));
    assert(display_present_prepare_owned(&fb,&air,&token));
    memset(image,0xff,sizeof image);
    for (unsigned pid=7;pid<=8;pid++) {
        assert(display_present_begin(pid) && !display_present_begin(pid+1));
        assert(!display_present_owned_staging(pid+1) && !display_present_frame(pid+1));
        uint64_t flags=service_window_test_irq_save();
        struct limine_framebuffer *s=display_present_owned_staging(pid);
        assert(s && s->pitch==5464 && s->address!=console_pixels);
        uint32_t *src=s->address;
        for (unsigned i=0;i<6;i++) {
            unsigned x=i==5?1365:126+i, y=i==5?767:6+i;
            src[y*1366+x]=100*pid+i;
            display_present_damage(x,y,2,2);
            assert(display_present_frame(pid));
            verify(src);
        }
        service_window_test_irq_restore(flags);
        if (pid==7) assert(display_present_end(pid));
        else display_present_release(pid);
        assert(live==AIR61_INHERITED && !display_present_active() && irq);
    }
    assert(stores==14 && borrows==12 && frees==2);
    assert(display_present_unprepare_owned(&token));
    assert(display_present_prepare_owned(&fb,&air,&token) && display_present_begin(9));
    fail_latch=true;
    assert(!display_present_frame(9) && !display_present_available());
    assert(!display_present_frame(9) && !display_present_end(9) && !display_present_begin(10));
    assert(!display_present_unprepare_owned(&token) && !display_access_allowed());
    assert(stores==15 && borrows==13 && frees==2 && pair.failed);
    for (unsigned i=0;i<AIR_PADDED;i++) assert(!console_pixels[i]);
    free((void *)(uintptr_t)switched_physical); /* Mock reset only. */
}
