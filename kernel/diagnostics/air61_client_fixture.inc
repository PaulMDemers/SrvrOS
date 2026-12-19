/* Exercise the actual pre-init process, syscalls and broker in the VM
 * after hardware refusal. The two images are CPU memory only. */
#include <srvros/display_access.h>
#include "../src/drivers/air61_present.h"
static struct air61_pair fixture_pair;
static struct display_access_token fixture_token;
static struct limine_framebuffer fixture_fb;
static uint64_t fixture_pa;
static unsigned fixture_frames;
static bool fixture_prepare(uint64_t pa,uint32_t w,uint32_t h) {
    return pa==fixture_pa && w==AIR_WIDTH && h==AIR_HEIGHT;
}
static bool fixture_available(void) {return !fixture_pair.failed;}
static bool fixture_active(void) {return fixture_pair.active;}
static bool fixture_begin(void) {return air61_pair_begin(&fixture_pair);}
static void fixture_damage(uint32_t x,uint32_t y,uint32_t w,uint32_t h) {
    if(!air61_damage(&fixture_pair.tiles,x,y,w,h))fixture_pair.failed=true;
}
static uint32_t *fixture_back(enum air61_image front,enum air61_image back) {
    if(front==back || back>=AIR61_INHERITED || !display_access_pinned(&fixture_token) ||
       !vmm_kernel_root_current(vmm_kernel_address_space()))return NULL;
    return (uint32_t *)fixture_fb.address+back*AIR_PADDED;
}
static bool fixture_publish(enum air61_image from,enum air61_image to) {
    if(from==to)return false;
    if(to!=AIR61_INHERITED){fixture_frames++;if(air61_home)air61_presented();}
    return true;
}
static const struct air61_provider fixture_io={fixture_back,fixture_publish};
static bool fixture_frame(const void *pixels,uint64_t pitch) {
    return air61_pair_frame(&fixture_pair,&fixture_io,pixels,pitch);
}
static bool fixture_end(void) {return air61_pair_end(&fixture_pair,&fixture_io);}
static const struct display_present_backend fixture_backend={
    .prepare=fixture_prepare,.available=fixture_available,.active=fixture_active,
    .begin=fixture_begin,.damage=fixture_damage,.frame=fixture_frame,.end=fixture_end
};
static void air61_client_fixture(void) {
    uint32_t a,b,c,d;
    __asm__ volatile("cpuid":"=a"(a),"=b"(b),"=c"(c),"=d"(d):"a"(1),"c"(0));
    if(!(c&(1u<<31)) || display_profile_is_air61_board() || !air61_desktop_fb())return;
    console_write("air61-fixture: RAM only, no display hardware\n");
    enum { pages=2*AIR_PADDED*4/4096 };
    fixture_pa=pmm_alloc_frames_tagged(pages,PMM_FRAME_GENERAL);
    if(!fixture_pa)return;
    fixture_fb=*air61_desktop_fb();
    fixture_fb.address=pmm_phys_to_virt(fixture_pa);
    fixture_fb.width=AIR_WIDTH;
    fixture_fb.height=AIR_HEIGHT;
    fixture_fb.pitch=AIR_STRIDE*4;
    /* A deferred console flush can still hold shared display access.
     * Drain it with IRQs enabled before the exclusive RAM handoff. */
    if(!console_sync()) {
        pmm_free_frame_range(fixture_pa,pages);
        console_write("air61-fixture: console did not drain\n");
        return;
    }
    uint64_t flags;
    __asm__ volatile("pushfq; popq %0; cli":"=r"(flags)::"memory");
    console_set_graphics_framebuffer(&fixture_fb);
    bool owned=display_access_acquire(61,&fixture_token);
    bool pinned=owned && display_access_pin(&fixture_token);
    bool prepared=pinned && display_present_prepare_owned(&fixture_fb,&fixture_backend,&fixture_token);
    console_printf("air61-prepare: owned=%u pinned=%u pa=%u bpp=%u model=%u\n",(uint64_t)owned,(uint64_t)pinned,fixture_pa,(uint64_t)fixture_fb.bpp,(uint64_t)fixture_fb.memory_model);
    bool exited=prepared && air61_run_desktop(air61_sustained?"--air61-sustained-ram":air61_drag_trial?"--air61-drag-ram":"--air61-window-ram");
    bool clean=vmm_diagnostic_sole_kernel_root(vmm_kernel_address_space()) &&
        (!prepared || display_present_unprepare_owned(&fixture_token)) &&
        (!pinned || display_access_unpin(&fixture_token)) &&
        (!owned || display_access_release(&fixture_token,true));
    if(clean) {
        console_set_graphics_framebuffer(NULL);
        pmm_free_frame_range(fixture_pa,pages);
    }
    __asm__ volatile("pushq %0; popfq"::"r"(flags):"memory","cc");
    console_printf("air61-fixture: prepared=%u frames=%u exited=%u clean=%u\n",
        (uint64_t)prepared,(uint64_t)fixture_frames,(uint64_t)exited,(uint64_t)clean);
}
