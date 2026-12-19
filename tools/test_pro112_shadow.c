#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
static bool interrupts=true,service,refuse;
static unsigned checkpoints,freed;
static uint64_t cr3=23;
uint64_t service_window_test_irq_save(void) { bool old=interrupts; interrupts=false; return old?512:0; }
void service_window_test_irq_restore(uint64_t flags) { interrupts=!!(flags&512); }
#define SRVROS_SERVICE_WINDOW_HOST_TEST
#include "../kernel/src/display_present.c"
#include "../kernel/diagnostics/pro112_shadow.c"
static _Alignas(4096) uint32_t front[HEIGHT][STRIDE],ram[HEIGHT][STRIDE];
static const struct pci_device gpu={.device=2,.vendor_id=0x8086,.device_id=0x0d26,
    .revision=8,.class_code=3,.bar={0xa0000004,0,0x9000000c}};
const struct pci_device *pci_find_by_class(uint8_t c,uint8_t s) {assert(c==3 && !s);return &gpu;}
bool scheduler_io_begin(void) {assert(!service);service=true;return true;}
void scheduler_io_end(void) {assert(service);service=false;}
void scheduler_io_checkpoint(void) {assert(service && cr3==23 && !display_present_can_write(7));checkpoints++;}
uint64_t vmm_current_address_space(void) {return cr3;}
uint64_t vmm_kernel_address_space(void) {return 11;}
void vmm_switch_address_space(uint64_t n) {assert(!interrupts);cr3=n;}
bool vmm_virt_to_phys(uint64_t va,uint64_t *pa) {
    if(va-(uintptr_t)front>=sizeof(front))return false;
    *pa=0x90000000ull+(va-(uintptr_t)front);return true;
}
void *pro112_shadow_memory(void) {return refuse?NULL:ram;}
void console_printf(const char *fmt,...) {(void)fmt;}
void console_set_graphics_framebuffer(struct limine_framebuffer *fb) {(void)fb;abort();}
uint64_t pmm_alloc_frames_tagged(uint64_t n,enum pmm_frame_tag t) {
    assert(t==PMM_FRAME_GENERAL);return refuse?0:(uintptr_t)calloc(n,4096);
}
void pmm_free_frame_range(uint64_t p,uint64_t n) {assert(n);freed++;free((void *)(uintptr_t)p);}
void *pmm_phys_to_virt(uint64_t p) {return (void *)(uintptr_t)p;}
int main(void) {
    struct limine_framebuffer fb={.address=front,.width=WIDTH,.height=HEIGHT,.pitch=STRIDE*4,
        .bpp=32,.memory_model=LIMINE_FRAMEBUFFER_RGB,.red_mask_size=8,.red_mask_shift=16,
        .green_mask_size=8,.green_mask_shift=8,.blue_mask_size=8};
    struct limine_framebuffer *fp=&fb;
    struct limine_framebuffer_response info={.framebuffer_count=1,.framebuffers=&fp};
    memset(front,0xcc,sizeof(front));memset(ram,0xaa,sizeof(ram));
    refuse=true;pro112_shadow_start(&info);assert(!display_present_available());
    refuse=false;pro112_shadow_start(&info);assert(display_present_available());
    refuse=true;assert(!display_present_begin(7) && display_present_handoff_idle());
    refuse=false;assert(display_present_begin(7) && !display_present_begin(9));
    assert(!display_present_frame(9) && !pro112_shadow_stop());
    struct limine_framebuffer *stage=display_present_owned_staging(7);
    assert(stage && stage->pitch==WIDTH*4 && !display_present_owned_staging(9));
    uint32_t *src=stage->address;
    for (unsigned i=0;i<WIDTH*HEIGHT;i++) src[i]=i+1;
    assert(display_present_frame(7) && shadow.full==1 && shadow.pixels==WIDTH*HEIGHT);
    assert(cr3==23 && interrupts && checkpoints>=ROWS);
    for(unsigned i=0;i<64;i++) {
        unsigned x=i ? (i*541)%WIDTH : WIDTH-1;
        unsigned y=i ? (i*341)%HEIGHT : HEIGHT-1;
        src[y*WIDTH+x]^=0x12345678;
        display_present_damage(x,y,3,3);
        assert(display_present_frame(7));
    }
    assert(shadow.frames==65 && shadow.full==3 && shadow.tiles<4*ROWS*COLS);
    for(unsigned y=0;y<HEIGHT;y++) {
        assert(!memcmp(front[y],src+y*WIDTH,WIDTH*4));
        assert(!memcmp(ram[y],src+y*WIDTH,WIDTH*4));
        for(unsigned x=WIDTH;x<STRIDE;x++)assert(front[y][x]==0xcccccccc && ram[y][x]==0xaaaaaaaa);
    }
    assert(display_present_end(7) && display_present_handoff_idle() && freed==1);
    assert(display_present_begin(7) && display_present_frame(7));
    assert(!front[0][0] && !ram[0][0]);
    ram[HEIGHT-1][WIDTH-1]^=1;
    while (shadow.frames%32) assert(display_present_frame(7));
    assert(!display_present_frame(7) && shadow.faults==1);
    assert(display_present_end(7) && pro112_shadow_stop() && !display_present_available());
    assert(freed==2 && !shadow.ram && !shadow.front && !shadow.token.epoch && !service);
    puts("Pro11,2 shadow: owner, staging, pitch, edge damage, padding, reopen, mismatch and retirement passed");
}
