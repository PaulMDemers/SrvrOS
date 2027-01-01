/* Exercise real lease and CR3 boundaries independently of the PCI transport. */
#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
static bool interrupts = true;
uint64_t service_window_test_irq_save(void) { bool old = interrupts; interrupts = false; return old ? 512 : 0; }
void service_window_test_irq_restore(uint64_t flags) { interrupts = !!(flags & 512); }
#define SRVROS_SERVICE_WINDOW_HOST_TEST
#include "../kernel/src/display_present.c"
static uint64_t cr3 = 11;
static bool active, available, begin_ok = true, frame_ok = true, end_ok = true;
static bool alloc_fail;
static struct limine_framebuffer *graphics;
static unsigned begins, frames, ends, checkpoints, damages,retired_ranges;
static uint32_t damage_x,damage_y,damage_w,damage_h;
static bool service_held;
static void (*service_callback)(void *);
static void *service_argument;
bool scheduler_io_begin(void) { if(service_held) return false; service_held=true;return true; }
void scheduler_io_end(void) { assert(service_held);service_held=false; }
void scheduler_io_checkpoint(void) { assert(service_held && cr3==23 && !display_present_can_write(7));checkpoints++; }
void virtio_gpu_present_set_checkpoint(void (*callback)(void *), void *argument) { service_callback=callback;service_argument=argument; }
static uint32_t pixels[32 * 16];
uint64_t vmm_current_address_space(void) { return cr3; }
uint64_t vmm_kernel_address_space(void) { return 11; }
void vmm_switch_address_space(uint64_t value) { assert(!interrupts); cr3 = value; }
bool vmm_virt_to_phys(uint64_t address, uint64_t *physical) { assert(address == (uint64_t)pixels); *physical = 0x80000000; return true; }
bool virtio_gpu_present_prepare(uint64_t physical, uint32_t w, uint32_t h) {
    assert(physical == 0x80000000 && w == 32 && h == 16); available = true; return true;
}
bool virtio_gpu_present_available(void) { return available; }
void console_set_graphics_framebuffer(struct limine_framebuffer *fb) { graphics=fb; }
uint64_t pmm_alloc_frames_tagged(uint64_t n, enum pmm_frame_tag tag) { (void)tag; return alloc_fail ? 0 : (uint64_t)(uintptr_t)calloc(n,4096); }
void pmm_free_frame_range(uint64_t physical, uint64_t n) { (void)n;retired_ranges++; free((void *)(uintptr_t)physical); }
void *pmm_phys_to_virt(uint64_t physical) { return (void *)(uintptr_t)physical; }
bool virtio_gpu_present_configure(uint32_t w,uint32_t h) { (void)w;(void)h;return true; }
bool virtio_gpu_present_active(void) { return active; }
bool virtio_gpu_present_begin(void) { assert(cr3 == 11 && !interrupts); begins++; active = begin_ok; return begin_ok; }
bool virtio_gpu_present_frame(const void *address, uint64_t pitch) {
    assert(cr3 == 11 && !interrupts && active && address && pitch);
    frames++; service_callback(service_argument); assert(cr3==11 && !interrupts); return frame_ok;
}
bool virtio_gpu_present_end(void) { assert(cr3 == 11 && !interrupts); ends++; active = false; return end_ok; }
void virtio_gpu_present_damage(uint32_t x,uint32_t y,uint32_t w,uint32_t h) { assert(cr3==11);damages++;damage_x=x;damage_y=y;damage_w=w;damage_h=h; }

static const struct display_present_backend virtio_backend = {
    .use_inherited_staging = true,
    .prepare = virtio_gpu_present_prepare,
    .available = virtio_gpu_present_available,
    .active = virtio_gpu_present_active,
    .begin = virtio_gpu_present_begin,
    .frame = virtio_gpu_present_frame,
    .end = virtio_gpu_present_end,
    .configure = virtio_gpu_present_configure,
    .damage = virtio_gpu_present_damage,
    .set_checkpoint = virtio_gpu_present_set_checkpoint,
};

static const struct display_access_token *fault_on_frame;
static bool fixed_frame(const void *address, uint64_t pitch) {
    assert(address == staging->address && address != pixels && pitch == 128);
    assert(*(const uint32_t *)address == 0x12345678 && pixels[0] == 0x76543210);
    bool ok = virtio_gpu_present_frame(address, pitch);
    if (fault_on_frame) assert(!display_access_release(fault_on_frame,false));
    if (!ok) active = false;
    return ok;
}

static unsigned dim_calls,early_calls;
static bool fixed_idle(void) {
    assert(cr3==11 && !interrupts && active);
    ++early_calls;
    return true;
}
static bool fixed_dim(bool dim) {
    assert(cr3==11 && !interrupts && active && dim==(dim_calls==0));
    ++dim_calls;
    return true;
}
static int fixed_brightness(unsigned percent) {
    assert(cr3==11 && !interrupts && active);
    return percent?(int)percent:14;
}
static const struct display_present_backend fixed_backend = {
    .brightness = fixed_brightness,
    .idle_dim = fixed_dim,.blank = fixed_dim,
    .prepare = virtio_gpu_present_prepare,
    .available = virtio_gpu_present_available,
    .active = virtio_gpu_present_active,
    .begin = virtio_gpu_present_begin,
    .frame = fixed_frame,
    .end = virtio_gpu_present_end,
    .set_checkpoint = virtio_gpu_present_set_checkpoint,
};

static void test_fixed_mode(struct limine_framebuffer *fb) {
    /* Start a simulated boot after disposing the previous test arena. */
    backend = NULL;
    staging = inherited = graphics = NULL;
    switched_physical = switched_frames = owner = 0;
    poisoned = active = false;
    begin_ok = frame_ok = end_ok = true;
    pixels[0] = 0x76543210;
    assert(display_present_prepare(fb, &fixed_backend));
    assert(!display_present_prepare(fb, &virtio_backend));
    uint64_t width, height;
    assert(!display_mode_switch_available() && display_mode_count() == 1 &&
        display_mode_get(0, &width, &height));
    assert(width == 32 && height == 16 && !display_mode_get(1, &width, &height));

    const unsigned old_begins = begins, old_frees = retired_ranges;
    alloc_fail = true;
    assert(!display_present_begin(7) && begins == old_begins && !graphics && !owner);
    alloc_fail = begin_ok = false;
    assert(!display_present_begin(7) && retired_ranges == old_frees + 1 && !graphics && !owner);
    begin_ok = true;
    assert(display_present_begin(7) && graphics && graphics->address != pixels && active);
    assert(display_mode_set(7, 0) && !display_mode_set(7, 1));
    uint32_t *image = graphics->address;
    assert(image[0] == 0 && image[32 * 16 - 1] == 0);
    image[0] = 0x12345678;
    const unsigned old_damage = damages;
    display_present_damage(0, 0, 1, 1);
    assert(damages == old_damage && display_present_frame(7));
    frame_ok = false;
    assert(!display_present_frame(7) && !graphics && retired_ranges == old_frees + 2);
    assert(!display_present_frame(7) && pixels[0] == 0x76543210);
    assert(display_present_end(7) && !owner && cr3 == 23 && interrupts);

    assert(display_present_begin(8) && graphics);
    end_ok = false;
    const uint64_t retained = switched_physical;
    assert(!display_present_end(8) && !display_present_can_write(8));
    assert(switched_physical == retained && graphics->address == (void *)(uintptr_t)retained);
    assert(pixels[0] == 0x76543210 && retired_ranges == old_frees + 2);
    free((void *)(uintptr_t)retained);
}

static void test_pinned_staging(struct limine_framebuffer *fb) {
    /* Start a simulated boot with the direct-write backend reset. */
    backend = NULL;
    staging = inherited = graphics = NULL;
    switched_physical = switched_frames = owner = 0;
    poisoned = active = false;
    frame_ok = end_ok = true;

    struct display_access_token token;
    assert(display_access_acquire(42,&token));
    assert(!display_present_prepare_owned(fb,&fixed_backend,&token));
    assert(display_access_pin(&token));
    const struct display_access_token foreign = {token.epoch, 54};
    assert(!display_present_prepare_owned(fb,&fixed_backend,&foreign));
    assert(!display_present_prepare_owned(fb,&virtio_backend,&token));
    assert(!display_present_prepare(fb,&fixed_backend));
    struct display_present_backend retina=fixed_backend;
    retina.pro112_desktop=true;
    retina.idle_begin=fixed_idle;
    retina.idle_minimum=fixed_idle;
    assert(!display_present_pro112_desktop());
    assert(display_present_prepare_owned(fb,&retina,&token));
    assert(display_present_pro112_desktop());
    assert(display_present_available() && !display_present_handoff_idle());
    assert(!display_present_can_write(7) && display_present_can_mute(7));
    assert(!display_present_idle_minimum(7) && !early_calls);
    assert(!display_present_idle_begin(7) && !early_calls);
    assert(!display_present_idle_dim(7,true));
    assert(display_present_begin(7) && !graphics && !display_access_allowed());
    assert(!display_present_idle_begin(8) && !early_calls);
    assert(display_present_idle_begin(7) && early_calls==1 && cr3==23 && interrupts);
    assert(!display_present_idle_dim(8,true) && !dim_calls);
    assert(display_present_brightness(8,50)<0 && display_present_brightness(7,101)<0);
    assert(display_present_brightness(7,0)==14 && display_present_brightness(7,50)==50 && cr3==23 && interrupts);
    assert(!display_present_blank(8,true) && !dim_calls);
    assert(display_present_blank(7,true) && display_present_blank(7,false) && dim_calls==2 && cr3==23 && interrupts);
    dim_calls=0;
    assert(display_present_idle_dim(7,true) && cr3==23 && interrupts);
    assert(!display_present_idle_minimum(8) && early_calls==1);
    assert(display_present_idle_minimum(7) && early_calls==2 && cr3==23 && interrupts);
    assert(display_present_idle_dim(7,false) && dim_calls==2 && cr3==23 && interrupts);
    assert(!display_present_can_mute(8));
    assert(!display_present_owned_staging(0) && !display_present_owned_staging(8));
    struct limine_framebuffer *private = display_present_owned_staging(7);
    assert(private && private->address != fb->address);
    *(uint32_t *)private->address = 0x12345678;
    assert(display_present_frame(7));
    assert(!display_present_unprepare_owned(&token));
    assert(display_access_unpin(&token));
    assert(!display_access_release(&token,true));
    assert(display_present_end(7) && !display_present_owned_staging(7));
    assert(!display_present_unprepare_owned(&foreign));
    assert(display_present_unprepare_owned(&token));
    assert(!display_present_pro112_desktop());
    assert(!display_access_allowed() && display_access_release(&token,true));

    struct display_access_token next;
    assert(display_access_acquire(42,&next) && display_access_pin(&next));
    assert(!display_present_prepare_owned(fb,&fixed_backend,&token));
    assert(display_present_prepare_owned(fb,&fixed_backend,&next));
    assert(!display_present_pro112_desktop());
    assert(display_present_begin(7));
    private = display_present_owned_staging(7);
    assert(private);
    *(uint32_t *)private->address = 0x12345678;
    const uint64_t retained = switched_physical;
    const unsigned frees = retired_ranges;
    fault_on_frame = &next;
    assert(!display_present_frame(7));
    fault_on_frame = NULL;
    assert(!display_present_can_write(7) && !display_present_frame(7) && !display_present_end(7));
    assert(!display_present_unprepare_owned(&next) && switched_physical == retained && retired_ranges == frees);
    assert(!display_access_allowed() && pixels[0] == 0x76543210);
    free((void *)(uintptr_t)retained);
}

int main(void) {
    struct limine_framebuffer fb = {.address=pixels,.width=32,.height=16,.pitch=128,
        .bpp=32,.memory_model=LIMINE_FRAMEBUFFER_RGB,.red_mask_size=8,.red_mask_shift=16,
        .green_mask_size=8,.green_mask_shift=8,.blue_mask_size=8};
    assert(!display_present_available() && !display_present_begin(7));
    const struct display_present_backend incomplete = {0};
    assert(!display_present_prepare(&fb, NULL) && !display_present_prepare(&fb, &incomplete));
    fb.red_mask_shift = 0; assert(!display_present_prepare(&fb, &virtio_backend)); fb.red_mask_shift = 16;
    assert(display_present_prepare(&fb, &virtio_backend) && display_present_available() &&
        display_mode_switch_available());
    struct display_access_token t;assert(display_access_acquire(1,&t) && display_present_handoff_idle());
    assert(!display_present_begin(7) && !display_present_frame(7) && !display_mode_set(7,1));
    assert(!begins && !frames && !ends && !display_present_can_write(0));
    assert(display_access_release(&t,true));
    assert(!display_present_prepare(&fb, &virtio_backend)); cr3 = 23;
    assert(!display_present_begin(0) && display_present_can_write(0));
    begin_ok = false; assert(!display_present_begin(7) && cr3 == 23 && interrupts);
    begin_ok = true; assert(display_present_begin(7) && cr3 == 23 && interrupts);
    assert(!display_present_begin(8) && !display_present_frame(8) && !display_present_end(8));
    assert(!display_present_can_write(0) && !display_present_can_write(8) && display_present_can_write(7));
    uint64_t w,h;
    assert(display_mode_count()==7 && display_mode_get(1,&w,&h) && w==1024 && h==768);
    alloc_fail=true; assert(!display_mode_set(7,1) && active && !graphics); alloc_fail=false;
    assert(!display_mode_set(8,1));
    assert(display_mode_set(7,1) && graphics && graphics->width==1024 && active);
    assert(display_mode_set(7,0) && !graphics && active);
    begin_ok=false; assert(!display_mode_set(7,1) && !graphics && !active && owner==7);
    assert(!display_present_active() && display_present_info_available() && display_mode_count()==7);
    begin_ok=true; assert(display_mode_set(7,1) && graphics && active && display_present_active());
    assert(display_mode_set(7,0) && !graphics && active);
    begins=2; ends=0; frames=0; checkpoints=0;
    cr3=11;display_present_damage(30,15,UINT64_MAX,UINT64_MAX);
    assert(damages==1 && damage_x==30 && damage_y==15 && damage_w==2 && damage_h==1);
    display_present_damage(UINT64_MAX,0,1,1);display_present_damage(0,0,0,1);assert(damages==1);cr3=23;
    assert(display_present_frame(7) && cr3 == 23 && interrupts && frames == 1);
    display_present_release(8); assert(active && ends == 0);
    display_present_release(7); assert(!active && ends == 1 && cr3 == 23 && interrupts);
    display_present_release(7); assert(ends == 1);
    assert(display_present_begin(8)); frame_ok = false;
    assert(!display_present_frame(8) && cr3 == 23 && interrupts);
    end_ok = false; assert(!display_present_end(8) && !display_present_can_write(0));
    assert(cr3 == 23 && interrupts && begins == 3 && ends == 2 && checkpoints == 2);
    poisoned=false;owner=0;available=true;end_ok=true;
    assert(display_present_begin(9));available=false;
    assert(!display_present_frame(9) && !display_present_can_write(9) && !display_present_can_write(0));
    assert(!display_present_end(9) && owner==9 && ends==2 && cr3==23 && interrupts);
    /* An uncertain reset must retain switched staging and its owner. */
    poisoned=false;owner=0;available=true;active=false;begin_ok=frame_ok=end_ok=true;
    assert(display_present_begin(7) && display_mode_set(7,1));
    uint64_t retained=switched_physical;unsigned old_frees=retired_ranges;
    struct limine_framebuffer *old_staging=staging;
    end_ok=false;assert(!display_present_end(7));
    assert(poisoned && owner==7 && switched_physical==retained && staging==old_staging);
    assert(retired_ranges==old_frees && !display_present_can_write(7));
    free((void *)(uintptr_t)retained); /* Dispose only the private host arena. */
    test_fixed_mode(&fb);
    test_pinned_staging(&fb);
    puts("display-present: PASS VirtIO lease, private fixed-mode staging, pinned owner, recovery and quarantine");
    return 0;
}
