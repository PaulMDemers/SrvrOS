/* Drive the real process lease, tile rotation, binding loop and primary
 * controller. MMIO, clock, allocator and scheduler are the host boundary. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
static bool interrupts=true, held;
static uint64_t root=0x1000;
uint64_t service_window_test_irq_save(void) { bool old=interrupts; interrupts=false; return old?512:0; }
void service_window_test_irq_restore(uint64_t flags) { interrupts=!!(flags&512); }
#define SRVROS_SERVICE_WINDOW_HOST_TEST
#include "../kernel/src/display_present.c"
#define NATIVE_DUMMY UINT64_C(0x8c001001)
#include "../kernel/src/drivers/intel_bdw_desktop.inc"

static unsigned checkpoints,arms,flushes,waits;
static uint64_t ticks,table[2][BDW_PRIVATE_PAGES];
static uint32_t programmed,live,frame=UINT32_MAX-1,latch;
static uint32_t images[2][DESK_BYTES/4],original=0xdeadbeef;
enum { NORMAL, TIMEOUT, UNCERTAIN, DRIFT, LOST, READER, PARTIAL, INVALIDATE, RETURN, STALL_RETIRE };
static unsigned error;

bool scheduler_io_begin(void) { if (held) return false; return held=true; }
void scheduler_io_end(void) { assert(held);held=false; }
void scheduler_io_checkpoint(void) {
    assert(held && !interrupts && root==0x2000 && !display_present_can_write(7));
    assert(!display_present_frame(7) && !display_present_end(7));
    ++checkpoints;
}
void console_set_graphics_framebuffer(struct limine_framebuffer *fb) { (void)fb;abort(); }
uint64_t vmm_current_address_space(void) { return root; }
uint64_t vmm_kernel_address_space(void) { return 0x1000; }
void vmm_switch_address_space(uint64_t r) { assert(!interrupts); root=r; }
bool vmm_virt_to_phys(uint64_t a,uint64_t *p) { assert(a==(uintptr_t)&original);*p=0xb0000000;return true; }
uint64_t pmm_alloc_frames_tagged(uint64_t n,enum pmm_frame_tag tag) {
    assert(tag==PMM_FRAME_GENERAL);return (uintptr_t)calloc(n,4096);
}
void *pmm_phys_to_virt(uint64_t a) { return (void *)(uintptr_t)a; }
void pmm_free_frame_range(uint64_t a,uint64_t n) { assert(n && !live && !desk.bound);free(pmm_phys_to_virt(a)); }

static bool desk_guard(void) {
    return root==desk.root && !interrupts && display_access_pinned(&desk.token);
}
static bool desk_readers(void) { return error!=READER; }
static bool desk_vector(bool bound) {
    assert(desk_guard());
    for (unsigned b=0;b<2;b++) for (unsigned i=0;i<BDW_PRIVATE_PAGES;i++)
        if (table[b][i]!=desk_entry(b,i,bound)) return false;
    return true;
}
static enum intel_gt_write desk_exchange(unsigned b,unsigned i,uint64_t old,uint64_t next) {
    assert(!live && !programmed && table[b][i]==old);
    table[b][i]=next;
    if (error==PARTIAL && b && i==35) return GT_WRITE_UNCERTAIN;
    return GT_WRITE_DONE;
}
static bool desk_invalidate(void) { ++desk.invalidations;return error!=INVALIDATE; }
static uint32_t desk_load(uint32_t reg) {
    assert(desk_guard());
    switch (reg) {
        case 0x70180:return 0xd8000400;
        case 0x70188:return 6144;
        case 0x6001c:return 0x059f0383;
        case 0x701a4:return 0;
        case 0x7019c:return programmed|8;
        case 0x701ac:return live;
        case 0x70040:return frame;
        default:abort();
    }
}
static uint64_t desk_clock(void) { return ++ticks; }
static enum intel_gt_write desk_arm(uint32_t target) {
    assert(live==programmed && target!=live && desk_vector(true));
    programmed=target;
    ++arms;
    return error==UNCERTAIN || (error==RETURN && !target) ? GT_WRITE_UNCERTAIN:GT_WRITE_DONE;
}
static bool desk_wait(void) {
    ticks+=500;
    if ((++waits%4)==0 && error!=TIMEOUT && !(error==STALL_RETIRE && live==programmed)) {
        ++frame;
        if (live!=programmed) { live=programmed;latch=frame; }
    }
    return true;
}
static void desk_flush(uint32_t *p) {
    unsigned b=desk.front==0?1:0;
    assert(p>=images[b] && p<images[b]+DESK_TILES*1024);
    assert(live!=desk_gpu[b] && live==programmed && (!arms || (uint32_t)(frame-latch)>=2));
    ++flushes;
}
static void desk_fence(void) {}
static void check_image(uint32_t *pixels) {
    assert(desk.front<2 && live==desk_gpu[desk.front] && original==0xdeadbeef);
    for (unsigned y=0;y<900;y++) for (unsigned x=0;x<1440;x++) {
        unsigned offset=(y/8*12+x/128)*1024+(y%8)*128+x%128;
        assert(images[desk.front][offset]==pixels[y*1440+x]);
    }
    for (unsigned i=DESK_TILES*1024-512;i<DESK_BYTES/4;i++) assert(!images[desk.front][i]);
}

int main(int argc,char **argv) {
    struct limine_framebuffer fb={.address=&original,.width=1440,.height=900,.pitch=6144,
        .bpp=32,.memory_model=LIMINE_FRAMEBUFFER_RGB,.red_mask_size=8,.red_mask_shift=16,
        .green_mask_size=8,.green_mask_shift=8,.blue_mask_size=8};
    desk.root=root;
    for (unsigned b=0;b<2;b++) {
        desk.image[b]=images[b];desk.physical[b]=0x2000000+b*0x1000000;
        for (unsigned i=0;i<BDW_PRIVATE_PAGES;i++) table[b][i]=desk_entry(b,i,false);
    }
    interrupts=false;
    assert(display_access_acquire(1,&desk.token) && display_access_pin(&desk.token));
    assert(display_present_prepare_owned(&fb,&desk_backend,&desk.token));
    interrupts=true;root=0x2000;
    unsigned mode=argc>1?(unsigned)atoi(argv[1]):NORMAL;
    if (mode==PARTIAL || mode==INVALIDATE) {
        error=mode;
        assert(!display_present_begin(7) && !arms && !flushes && desk.stores);
    } else {
        assert(display_present_begin(7) && !display_present_begin(8) && !display_present_frame(8));
        uint32_t *pixels=display_present_owned_staging(7)->address;
        assert(!display_present_owned_staging(8) && !display_access_enter());
        for (unsigned i=0;i<1440*900;i++) pixels[i]=i;
        assert(display_present_frame(7) && flushes==DESK_TILES && frame==1);
        check_image(pixels);
        assert(display_present_frame(7) && arms==1);
        if (mode) {
            error=mode;
            if (error==DRIFT) live=desk_gpu[1];
            if (error==LOST) table[1][123]++;
            display_present_damage(3,3,1,1);
            if (mode==RETURN) assert(!display_present_end(7));
            else assert(!display_present_frame(7));
            if (mode==DRIFT || mode==LOST || mode==READER) assert(flushes==DESK_TILES && arms==1);
        } else {
            for (unsigned n=1;n<=101;n++) {
                unsigned x=n==1?1439:(n*137)%1440,y=n==1?899:(n*19)%900;
                pixels[y*1440+x]=0xff000000+n;
                display_present_damage(x,y,n==1?UINT64_MAX:1,n==1?UINT64_MAX:1);
                unsigned before=flushes;
                assert(display_present_frame(7) && desk.front==n%2);
                assert(flushes-before==(n==1?DESK_TILES:2));
                if (n<=4 || n==101) check_image(pixels);
            }
            display_present_release(7);
            assert(!live && !desk.active && !desk.bound && !switched_physical);
            assert(display_present_begin(7) && display_present_frame(7) && display_present_end(7));
            assert(arms==105 && desk.retired==arms && desk.frames==103 && desk.sessions==2);
            assert(desk.stores==8*BDW_PRIVATE_PAGES && desk.invalidations==4);
            assert(display_present_unprepare_owned(&desk.token) && display_access_unpin(&desk.token));
            assert(display_access_release(&desk.token,true) && display_present_handoff_idle());
        }
    }
    if (mode) {
        unsigned f=flushes,a=arms;
        assert(desk.fault && poisoned && display_access_pinned(&desk.token));
        assert(!display_present_begin(7) && !display_present_frame(7) && !display_present_end(7));
        assert(!display_present_unprepare_owned(&desk.token) && f==flushes && a==arms);
    }
    assert(root==0x2000 && interrupts && !held && checkpoints);
    return 0;
}
