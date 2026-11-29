#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define SRVROS_SYSCALL_POLL_HOST_TEST
#define SRVROS_SERVICE_WINDOW_HOST_TEST
#define SRVROS_AP_PROBE
#include "../kernel/src/arch/x86_64/syscall.c"
static unsigned depth,checkpoints,allocations,calls,observed;
static bool foreign,fail_alloc,deny_after_first,fail_surface,fail_framebuffer,irq_held;
static bool trial_active,trial_claimed;
static unsigned guarded_calls;
static uint64_t address_space=0x2000;
uint64_t service_window_test_irq_save(void) {assert(!irq_held);irq_held=true;return 0;}
void service_window_test_irq_restore(uint64_t flags) {(void)flags;assert(irq_held);irq_held=false;}
bool scheduler_io_begin(void) {if(foreign)return false;depth++;return true;}
void scheduler_io_end(void) {assert(depth && !allocations);depth--;}
void scheduler_io_checkpoint(void) {assert(depth && address_space==0x2000);checkpoints++;}
bool vmm_user_range_mapped(uint64_t p,uint64_t bytes,bool writable) {
    (void)writable;return p && bytes && !(deny_after_first && checkpoints);
}
void *kmalloc(size_t bytes) {if(fail_alloc)return NULL;void *p=malloc(bytes);assert(p);allocations++;return p;}
void kfree(void *p) {if(p){assert(allocations && (depth||foreign));allocations--;free(p);}}
struct process *process_current(void) {return (struct process *)1;}
uint64_t process_pid(const struct process *p) {assert(p==(struct process *)1);return 7;}
uint64_t vmm_current_address_space(void) {return address_space;}
uint64_t vmm_kernel_address_space(void) {return 0x1000;}
void vmm_switch_address_space(uint64_t space) {assert(space==0x1000 || space==0x2000);address_space=space;}
bool console_blit_rgb_scaled(uint64_t x,uint64_t y,uint64_t w,uint64_t h,const uint32_t *pixels,uint64_t stride,uint64_t scale) {
    (void)x;(void)y;assert(address_space==0x1000 && w*h*4<=65536 && stride==w && scale==1);
    assert(pixels[0]==0x12345678);calls++;return !fail_framebuffer;
}
void platform_haswell_vblank_blit(uint64_t pid) {
    assert(pid==7 && irq_held && address_space==0x2000 && depth && calls==checkpoints+1);
    observed++;
}
bool platform_haswell_present_active(void) {return trial_active;}
bool gui_server_is_owner(uint64_t pid) {return pid==7;}
int platform_haswell_present_claim(uint64_t pid) {
    assert(trial_active && pid==7 && !trial_claimed);
    trial_claimed=true;return 1;
}
void platform_haswell_present_release(void) {assert(trial_claimed);trial_claimed=false;}
int platform_haswell_present_copy(uint64_t pid,const uint16_t *spans,unsigned count,const uint32_t *pixels) {
    assert(trial_claimed && address_space==0x1000 && pid==7 && count==1 && spans[0]==5);
    for(unsigned i=0;i<86;i++)assert(pixels[i]==0x12345678);
    guarded_calls++;return 1;
}
int64_t gui_surface_blit(uint64_t pid,uint64_t id,uint64_t x,uint64_t y,uint64_t w,uint64_t h,const uint32_t *pixels,uint64_t stride) {
    (void)x;(void)y;assert(pid==7 && id==99 && w*h*4<=65536 && stride==w && pixels[0]==0x12345678);calls++;
    return fail_surface && checkpoints?-1:0;
}
int64_t gui_surface_copy(uint64_t pid,uint64_t id,uint64_t x,uint64_t y,uint64_t w,uint64_t h,uint32_t *pixels,uint64_t stride) {
    (void)x;(void)y;assert(pid==7 && id==99 && w*h*4<=65536 && stride==w);calls++;
    if(fail_surface && checkpoints)return -1;
    for(uint64_t i=0;i<w*h;i++)pixels[i]=0xabcdef12;
    return 0;
}
static void reset(void) {assert(!depth && !allocations && !irq_held && address_space==0x2000);checkpoints=calls=observed=0;foreign=fail_alloc=deny_after_first=fail_surface=fail_framebuffer=false;}
int main(void) {
    uint32_t *pixels=malloc(512*128*4);assert(pixels);
    for(unsigned i=0;i<512*128;i++)pixels[i]=0x12345678;
    struct srv_gfx_blit_rect gfx={.pixels=pixels,.width=512,.height=128,.stride=512};
    struct srv_gui_surface_rect surface={.abi_version=SRV_ABI_VERSION,.struct_size=sizeof(surface),.pixels=pixels,.surface_id=99,.width=512,.height=128,.stride=512};
    reset();assert(!syscall_gfx_blit_copy(gfx,1));assert(calls==4 && checkpoints==4 && observed==4 && !depth && !allocations);
    reset();fail_framebuffer=true;assert(syscall_gfx_blit_copy(gfx,1)==-1);assert(calls==1 && !checkpoints && !observed);
    reset();trial_active=true;
    assert(syscall_gfx_blit_copy(gfx,1)==-1 && !calls && !allocations);
    struct srv_hsw_present request={.abi_version=SRV_ABI_VERSION,.struct_size=sizeof(request),.canvas=pixels,.count=1,.spans={5}};
    assert(syscall_hsw_present(&request)==1 && guarded_calls==1 && address_space==0x2000 && !trial_claimed);
    request.spans[0]=HSW_PRESENT_SPAN_COUNT;
    assert(syscall_hsw_present(&request)==-1 && guarded_calls==1 && !trial_claimed);
    trial_active=false;
    assert(syscall_hsw_present(&request)==-1 && guarded_calls==1 && !trial_claimed);
    reset();assert(!syscall_gui_surface_blit(&surface));assert(calls==4 && checkpoints==4 && !observed && !depth && !allocations);
    reset();assert(!syscall_gui_surface_copy(&surface));assert(calls==4 && checkpoints==4 && !depth && !allocations);
    for(unsigned i=0;i<512*128;i++)assert(pixels[i]==0xabcdef12);
    reset();fail_alloc=true;assert(syscall_gui_surface_copy(&surface)==-1);assert(!calls && !depth && !allocations);
    reset();fail_surface=true;assert(syscall_gui_surface_copy(&surface)==-1);assert(calls==2 && checkpoints==1 && !depth && !allocations);
    reset();deny_after_first=true;assert(syscall_gui_surface_copy(&surface)==-1);assert(checkpoints==1 && !depth && !allocations);
    reset();foreign=true;assert(!syscall_gui_surface_copy(&surface));assert(calls==4 && !checkpoints && !depth && !allocations);
    free(pixels);puts("graphics-service: PASS bounded chunks, restored CR3, revalidation/failure cleanup, private-buffer lifetime and foreign-owner fallback");
}

bool display_present_can_write(uint64_t pid) { (void)pid; return true; }
