#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define SRVROS_SYSCALL_POLL_HOST_TEST
#define SRVROS_SERVICE_WINDOW_HOST_TEST
#include "../kernel/src/arch/x86_64/syscall.c"
static unsigned depth,checkpoints,allocations,calls;
static bool foreign,fail_alloc,deny_after_first,fail_surface;
static bool revoke_display,display_denied;
static bool lost_owner,lost_mute,lost_present,window_active,cancel_at_checkpoint,cancel_pending;
static unsigned probes,alloc_attempts,fail_chunk;
static uintptr_t inaccessible;
static uint32_t expected_pixel;
static uint64_t address_space=0x2000;
uint64_t service_window_test_irq_save(void) {assert(!window_active);window_active=true;return 0;}
void service_window_test_irq_restore(uint64_t flags) {assert(!flags && window_active && !allocations && !depth);window_active=false;}
bool scheduler_io_begin(void) {if(foreign)return false;depth++;return true;}
void scheduler_io_end(void) {assert(depth && !allocations);depth--;}
void scheduler_io_checkpoint(void) {assert(depth && address_space==0x2000);checkpoints++;
    if(cancel_at_checkpoint) {assert(allocations==1);cancel_pending=true;}
}
bool vmm_user_range_mapped(uint64_t p,uint64_t bytes,bool writable) {
    (void)writable;probes++;return p && p!=inaccessible && bytes && !(deny_after_first && checkpoints);
}
void *kmalloc(size_t bytes) {alloc_attempts++;if(fail_alloc)return NULL;void *p=malloc(bytes);assert(p);allocations++;return p;}
void kfree(void *p) {if(p){assert(allocations && (depth||foreign));allocations--;free(p);}}
struct process *process_current(void) {return (struct process *)1;}
struct process_credentials process_get_credentials(const struct process *p) {
    assert(p==process_current());
    return (struct process_credentials){.uid=1000,.gid=1000};
}
bool process_scope_display_allowed(const struct process *p) {
    assert(p==process_current());
    return !display_denied && (!revoke_display || !checkpoints);
}
bool gui_server_is_owner(uint64_t pid) {return pid==7 && !lost_owner;}
bool console_framebuffer_muted_by(uint64_t pid) {return pid==7 && !lost_mute;}
uint64_t process_pid(const struct process *p) {assert(p==(struct process *)1);return 7;}
uint64_t vmm_current_address_space(void) {return address_space;}
uint64_t vmm_kernel_address_space(void) {return 0x1000;}
void vmm_switch_address_space(uint64_t space) {assert(space==0x1000 || space==0x2000);address_space=space;}
#include "test_root_scope.inc"
bool console_blit_rgb_scaled_for(uint64_t pid,uint64_t x,uint64_t y,uint64_t w,uint64_t h,const uint32_t *pixels,uint64_t stride,uint64_t scale) {
    assert(pid == 7);
    (void)x;(void)y;assert(address_space==0x1000 && w*h*4<=65536 && stride==w && scale==1);
    assert(pixels[0]==expected_pixel);calls++;return calls!=fail_chunk;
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
static void reset(void) {
    assert(!depth && !allocations && address_space==0x2000);
    assert(!window_active);
    lost_owner=lost_mute=lost_present=cancel_at_checkpoint=cancel_pending=false;
    expected_pixel=0x12345678;inaccessible=0;
    probes=alloc_attempts=fail_chunk=0;
    checkpoints=calls=0;
    foreign=fail_alloc=deny_after_first=fail_surface=revoke_display=display_denied=false;
}
/* The 2560x1600 startup upload has six rows per 64 KiB staging buffer.
 * A foreign owner suppresses scheduler admission, not the actual copies. */
static void full_frame_service(void) {
    enum { width=2560, height=1600 };
    uint32_t *pixels=malloc(width*height*sizeof(*pixels));
    assert(pixels);
    for(unsigned i=0;i<width*height;i++)pixels[i]=0x12345678;
    struct srv_gfx_blit_rect frame={.abi_version=SRV_ABI_VERSION,.struct_size=sizeof(frame),
        .pixels=pixels,.width=width,.height=height,.stride=width};
    for(unsigned i=0;i<2;i++) {
        reset();
        foreign=i==0;
        assert(!syscall_gfx_blit_rect(&frame));
        assert(calls==267 && checkpoints==(foreign?0u:267u));
        assert(!depth && !allocations && address_space==0x2000);
    }
    /* Dispatch from the raw argument after admission. Changes while parked
     * must be checked before writing even the first chunk. */
    reset();
    frame.struct_size--;
    assert(syscall_gfx_blit_rect(&frame)==-1 && !calls && !checkpoints);
    frame.struct_size++;
    frame.pixels=NULL;
    assert(syscall_gfx_blit_rect(&frame)==-1 && !calls && !checkpoints);
    frame.pixels=pixels;
    display_denied=true;
    assert(syscall_gfx_blit_rect(&frame)==-1 && !calls && !checkpoints);
    reset();
    fail_alloc=true;
    assert(syscall_gfx_blit_rect(&frame)==-1 && !calls && !checkpoints);
    reset();
    free(pixels);
}
/* Host-only admission model. The scheduler fixture exercises real parking,
 * wake and forced removal. Here the hook represents changes while parked.
 * Never stage a request or retain a service window across that hook. */
enum blit_change {
    CLEAN_WAKE, CANCEL_WAKE, LOST_HEADER, BAD_VERSION, SHORT_HEADER, BAD_STRIDE,
    LOST_SOURCE, REPLACED_SOURCE, LOST_SCOPE, LOST_OWNER, LOST_MUTE, LOST_PRESENT,
    NO_MEMORY, FAIL_FIRST, FAIL_SECOND, UNMAP_SECOND, CANCEL_IN_COPY
};

static int64_t deferred_trial(struct srv_gfx_blit_rect *user, enum blit_change change,
                              uint32_t *replacement, unsigned renewals) {
    unsigned waits=0;
    foreign=true;
    while(foreign) {
        assert(!depth && !allocations && !calls && !checkpoints && !probes && !alloc_attempts);
        assert(address_space==0x2000 && !window_active);
        waits++;
        if(waits<=renewals)continue;
        foreign=false;
        switch(change) {
        case CANCEL_WAKE: return SRV_ERR_INTR;
        case LOST_HEADER: inaccessible=(uintptr_t)user; break;
        case BAD_VERSION: user->abi_version++; break;
        case SHORT_HEADER: user->struct_size--; break;
        case BAD_STRIDE: user->stride=user->width-1; break;
        case LOST_SOURCE: inaccessible=(uintptr_t)user->pixels; break;
        case REPLACED_SOURCE: user->pixels=replacement; expected_pixel=replacement[0]; break;
        case LOST_SCOPE: display_denied=true; break;
        case LOST_OWNER: lost_owner=true; break;
        case LOST_MUTE: lost_mute=true; break;
        case LOST_PRESENT: lost_present=true; break;
        case NO_MEMORY: fail_alloc=true; break;
        case FAIL_FIRST: fail_chunk=1; break;
        case FAIL_SECOND: fail_chunk=2; break;
        case UNMAP_SECOND: deny_after_first=true; break;
        case CANCEL_IN_COPY: cancel_at_checkpoint=true; break;
        case CLEAN_WAKE: break;
        }
    }
    assert(waits==renewals+1 && !foreign);
    return syscall_gfx_blit_rect(user);
}

static void deferred_service(void) {
    enum { width=512, height=128 };
    uint32_t *src=malloc(width*height*4),*other=malloc(width*height*4);
    assert(src && other);
    for(unsigned i=0;i<width*height;i++){src[i]=0x12345678;other[i]=0x87654321;}
    for(unsigned pass=0;pass<2;pass++) {
        for(enum blit_change mode=CLEAN_WAKE;mode<=CANCEL_IN_COPY;mode++) {
            reset();
            struct srv_gfx_blit_rect frame={.abi_version=SRV_ABI_VERSION,.struct_size=sizeof(frame),
                .pixels=src,.width=width,.height=height,.stride=width};
            int64_t result=deferred_trial(&frame,mode,other,pass?18:0);
            assert(!depth && !allocations && !window_active && address_space==0x2000);
            if(mode==CANCEL_WAKE) {
                assert(result==SRV_ERR_INTR && !probes && !alloc_attempts && !calls && !checkpoints);
            } else if(mode==CLEAN_WAKE || mode==REPLACED_SOURCE || mode==CANCEL_IN_COPY) {
                assert(!result && calls==4 && checkpoints==4 && alloc_attempts==1);
                /* A pending exit is consumed by the syscall boundary after cleanup. */
                assert(cancel_pending==(mode==CANCEL_IN_COPY));
            } else {
                assert(result==-1 && probes);
                assert(calls==(mode==FAIL_SECOND?2u:mode==FAIL_FIRST||mode==UNMAP_SECOND?1u:0u));
                assert(checkpoints==(mode==FAIL_SECOND||mode==UNMAP_SECOND?1u:0u));
                if(mode<=LOST_SOURCE)assert(!alloc_attempts);
                else assert(alloc_attempts==1);
            }
        }
    }
    reset();free(src);free(other);
    puts("deferred-blit model: PASS 34 wake, revalidation, cancellation and cleanup cases");
}

/* Exercise 108 complete 64 KiB chunks and untouched padding. A lost
 * surface or destination after a checkpoint must leave the suffix alone. */
static void surface_readback(void) {
    enum { width=2048, stride=width+1, height=864 };
    uint32_t *pixels=malloc(stride*height*sizeof(*pixels));
    assert(pixels);
    struct srv_gui_surface_rect r={.abi_version=SRV_ABI_VERSION,.struct_size=sizeof(r),
        .pixels=pixels,.surface_id=99,.width=width,.height=height,.stride=stride};
    for(unsigned i=0;i<4;i++) {
        reset();
        memset(pixels,0,stride*height*sizeof(*pixels));
        fail_surface=i==1;
        deny_after_first=i==2;
        foreign=i==3;
        bool partial=fail_surface || deny_after_first;
        assert(syscall_gui_surface_copy(&r)==(partial?-1:0));
        assert(calls==(partial?2u:108u) && checkpoints==(foreign?0u:partial?1u:108u));
        assert(!allocations && !depth && !window_active && address_space==0x2000);
        for(unsigned y=0;y<height;y++)
            for(unsigned x=0;x<stride;x++)
                assert(pixels[y*stride+x]==(x<width && (!partial || y<8)?0xabcdef12u:0u));
    }
    reset();
    free(pixels);
}
int main(void) {
    surface_readback();
    deferred_service();
    full_frame_service();
    uint32_t *pixels=malloc(512*128*4);assert(pixels);
    for(unsigned i=0;i<512*128;i++)pixels[i]=0x12345678;
    struct srv_gfx_blit_rect gfx={.pixels=pixels,.width=512,.height=128,.stride=512};
    struct srv_gui_surface_rect surface={.abi_version=SRV_ABI_VERSION,.struct_size=sizeof(surface),.pixels=pixels,.surface_id=99,.width=512,.height=128,.stride=512};
    reset();assert(!syscall_gfx_blit_copy(gfx,1));assert(calls==4 && checkpoints==4 && !depth && !allocations);
    reset();revoke_display=true;
    assert(syscall_gfx_blit_copy(gfx,1)==-1);
    assert(calls==1 && checkpoints==1 && !depth && !allocations);
    reset();assert(!syscall_gui_surface_blit(&surface));assert(calls==4 && checkpoints==4 && !depth && !allocations);
    reset();assert(!syscall_gui_surface_copy(&surface));assert(calls==4 && checkpoints==4 && !depth && !allocations);
    for(unsigned i=0;i<512*128;i++)assert(pixels[i]==0xabcdef12);
    reset();fail_alloc=true;assert(syscall_gui_surface_copy(&surface)==-1);assert(!calls && !depth && !allocations);
    reset();fail_surface=true;assert(syscall_gui_surface_copy(&surface)==-1);assert(calls==2 && checkpoints==1 && !depth && !allocations);
    reset();deny_after_first=true;assert(syscall_gui_surface_copy(&surface)==-1);assert(checkpoints==1 && !depth && !allocations);
    reset();foreign=true;assert(!syscall_gui_surface_copy(&surface));assert(calls==4 && !checkpoints && !depth && !allocations);
    free(pixels);puts("graphics-service: PASS bounded chunks, restored CR3, revalidation/failure cleanup, private-buffer lifetime and foreign-owner fallback");
}

bool display_present_can_write(uint64_t pid) { return pid==7 && !lost_present; }
