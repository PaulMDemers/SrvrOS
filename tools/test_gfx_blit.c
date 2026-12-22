/* Exercise real syscall validation/copy/chunking with bounded user mappings. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define SRVROS_SERVICE_WINDOW_HOST_TEST
#define SRVROS_SYSCALL_IO_HOST_TEST
#include "../kernel/src/arch/x86_64/syscall.c"
static struct srv_gfx_blit_scaled_rect request;
static _Alignas(4096) uint32_t pixels[2560*1600+1];
static unsigned page_checks,fail_page;
static uint64_t address_space=7,rows_done,calls;
static bool fail_alloc,fail_blit,deny_pixels,deny_writer;
static bool have_process=true,gui_owner,muted_owner,local_user,display_allowed;
static unsigned present_calls;
static unsigned service_depth;
uint64_t service_window_test_irq_save(void) {return 0;}
void service_window_test_irq_restore(uint64_t flags) {(void)flags;}
bool scheduler_io_begin(void) {service_depth++;return true;}
void scheduler_io_end(void) {assert(service_depth);service_depth--;}
void scheduler_io_checkpoint(void) {assert(service_depth && address_space==7);}
bool vmm_user_range_mapped(uint64_t address,uint64_t length,bool writable) {
    assert(!writable);
    if (address>=(uint64_t)pixels && address<(uint64_t)(pixels+2560*1600+1) && length<=4096) {
        assert((address&4095)+length<=4096);
        if (++page_checks==fail_page) return false;
    }
    uint64_t starts[]={(uint64_t)&request,(uint64_t)pixels};
    uint64_t sizes[]={sizeof(request),deny_pixels?0:sizeof(pixels)};
    for(unsigned i=0;i<2;i++) if(address>=starts[i] && address-starts[i]<=sizes[i] && length<=sizes[i]-(address-starts[i])) return true;
    return false;
}
void *kmalloc(size_t size) { assert(size<=65536);return fail_alloc?NULL:malloc(size); }
void kfree(void *ptr) { free(ptr); }
uint64_t vmm_current_address_space(void) { return address_space; }
uint64_t vmm_kernel_address_space(void) { return 11; }
void vmm_switch_address_space(uint64_t space) { address_space=space; }
#include "test_root_scope.inc"
bool console_blit_rgb_scaled_for(uint64_t pid,uint64_t x,uint64_t y,uint64_t w,uint64_t h,const uint32_t *copy,uint64_t stride,uint64_t scale) {
    assert(pid == (have_process ? 7 : 0));
    assert(address_space==11 && x==request.source.x && y==request.source.y+rows_done*scale);
    assert(w==request.source.width && stride==w && scale==request.scale);
    for(uint64_t row=0;row<h;row++) for(uint64_t col=0;col<w;col++)
        assert(copy[row*stride+col]==request.source.pixels[(rows_done+row)*request.source.stride+col]);
    rows_done+=h;calls++;return !fail_blit;
}
static void setup(void) {
    request=(struct srv_gfx_blit_scaled_rect){.source={.abi_version=SRV_ABI_VERSION,.struct_size=sizeof(request),
        .x=7,.y=9,.width=4000,.height=20,.stride=4096,.pixels=pixels},.scale=2};
    page_checks=fail_page=0;
    rows_done=calls=0;fail_alloc=fail_blit=deny_pixels=deny_writer=false;address_space=7;
}
static void rejected(void) { assert(syscall_gfx_blit_scaled_rect(&request)==-1 && !calls && address_space==7); }
static void retina(void) {
    for (unsigned offset=0;offset<=1;offset++) {
        setup();
        request.scale=1;
        request.source.struct_size=sizeof(request.source);
        request.source.width=request.source.stride=2560;
        request.source.height=1600;
        request.source.pixels=pixels+offset;
        assert(!syscall_gfx_blit_rect(&request.source));
        assert(calls==267 && rows_done==1600 && !service_depth && address_space==7);
#ifdef SRVROS_PRO121_PACKED_BLIT
        assert(page_checks==(offset?4267u:4000u));
#else
        assert(page_checks==(offset?5600u:4800u));
#endif
        printf("Retina offset=%u page_checks=%u chunks=%llu\n",offset,page_checks,(unsigned long long)calls);
        /* Withdraw a page after initial validation. No partial chunk may
         * reach the framebuffer. */
        fail_page=page_checks;
        page_checks=0;
        rows_done=calls=0;
        assert(syscall_gfx_blit_rect(&request.source)==-1);
        assert(calls==266 && rows_done==1596 && !service_depth && address_space==7);
    }
}
int main(void) {
    setup();scope_refuse_switch=true;rejected();scope_refuse_switch=false;
    assert(!scope_refs && !test_scopes.top && !service_depth);
    for(unsigned i=0;i<sizeof(pixels)/sizeof(*pixels);i++) pixels[i]=i;
    retina();
    setup();assert(!syscall_gfx_blit_scaled_rect(&request));assert(calls==5 && rows_done==20 && address_space==7);
    setup();request.scale=1;request.source.struct_size=sizeof(request.source);
    assert(!syscall_gfx_blit_rect(&request.source) && rows_done==20 && address_space==7);
    setup();request.source.abi_version++;rejected();
    setup();request.source.struct_size--;rejected();
    setup();request.scale=0;rejected();
    setup();request.scale=3;rejected();
    setup();request.source.width=4097;rejected();
    setup();request.source.height=0;rejected();
    setup();request.source.stride=3999;rejected();
    setup();request.source.stride=UINT64_MAX;rejected();
    setup();request.source.x=UINT64_MAX;rejected();
    setup();request.source.y=UINT64_MAX;rejected();
    setup();request.source.pixels=NULL;rejected();
    setup();deny_pixels=true;rejected();
    setup();deny_writer=true;rejected();
    setup();fail_alloc=true;rejected();
    setup();fail_blit=true;assert(syscall_gfx_blit_scaled_rect(&request)==-1 && calls==1 && address_space==7);
    setup();have_process=false;rejected();
    assert(syscall_gfx_present(0)==-1 && !present_calls);
    have_process=true;local_user=true;
    assert(syscall_gfx_present(0)==-1 && !present_calls);
    gui_owner=true;assert(syscall_gfx_present(0)==-1 && !present_calls);
    muted_owner=true;rejected();
    display_allowed=true;gui_owner=false;rejected();
    gui_owner=true;muted_owner=false;rejected();
    muted_owner=true;
    assert(!syscall_gfx_blit_scaled_rect(&request) && calls==5);
    assert(syscall_gfx_present(0)==0 && present_calls==1);
    assert(syscall_gfx_present(1)==0 && syscall_gfx_present(2)==0 && present_calls==3);
    puts("gfx-blit-host-test: PASS (ABI, scales, mapped bounds, stride, overflow, chunk copy, restore on failure)");
}

bool display_present_can_write(uint64_t pid) { (void)pid; return !deny_writer; }
struct process *process_current(void) { return have_process ? (struct process *)1 : NULL; }
struct process_credentials process_get_credentials(const struct process *p) {
    assert(p && p==process_current());
    return (struct process_credentials){.uid=local_user ? 1000 : 0};
}
bool process_scope_display_allowed(const struct process *p) {assert(p==process_current());return display_allowed;}
uint64_t process_pid(const struct process *p) { assert(p==(struct process *)1); return 7; }
bool gui_server_is_owner(uint64_t pid) { assert(pid==7);return gui_owner; }
bool console_framebuffer_muted_by(uint64_t pid) { assert(pid==7);return muted_owner; }
bool display_present_begin(uint64_t pid) { assert(pid==7);present_calls++;return true; }
bool display_present_frame(uint64_t pid) { assert(pid==7);present_calls++;return true; }
bool display_present_end(uint64_t pid) { assert(pid==7);present_calls++;return true; }
