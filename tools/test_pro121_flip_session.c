/* Full fixed-mode Home adapter including the actual display and interval
 * owners. Emulate the MMIO window and CPU page mappings with private RAM. */
#define PRO121_FLIP_HOST_TEST
#define SRVROS_SERVICE_WINDOW_HOST_TEST
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <srvros/x86_cache.h>
#include <srvros/timer.h>
#include <srvros/intel_boot_claim.h>
#include <srvros/scanout_space.h>
#include "../kernel/src/drivers/pro121_fences.h"
#include "../kernel/src/display_present.c"

enum { UP_WELL=0, UP_PIPE=5, P121_RING_FIRST=16111, P121_RING_FENCE=8704*4096 };
static _Alignas(4096) unsigned char simulated_aperture[0x1000000+25*4096];
static _Alignas(4096) uint32_t pipe_a[1024],well[1024],gop[4000*1024];
static struct {
    struct limine_framebuffer *fb;
    struct x86_cache_snapshot cache;
    uint64_t boot[PRO121_TOTAL],spare[P121_SPAN],fence[INTEL_BACKING_FENCES];
} flip_layout;
struct adapter { uint64_t cr3;struct pci_device *gpu; };
static struct {struct adapter a;} upload;
static uint64_t ticks=1,root=1;
static bool upload_boot_ok=true,irq=true,held,pipe_writable,radio=true;
static unsigned attempts,fail_at,slices;
static uint64_t physical[4121],attributes[4121];
static uint64_t capture_page_va(struct adapter *a,unsigned i) {
    assert(a==&upload.a && (i==UP_WELL || i==UP_PIPE));
    return (uintptr_t)(i?pipe_a:well);
}
static bool upload_leaf(unsigned i) {return i==UP_WELL;}
static bool upload_identity(void) {return true;}
static bool upload_mode(void) {return true;}
static bool p121_ring_held(void) {return true;}
static bool bcm43602_exit_fenced(void) {return radio;}
static bool backing_range_reserved(uint64_t pa,uint64_t n) {return pa>=0xc0000000 && n==4096;}
static bool read_cpu(void *ctx,struct x86_cache_cpu *c) {
    (void)ctx;
    *c=(struct x86_cache_cpu){{0x756e6547,0x49656e69,0x6c65746e},0x306d4,0x11000,39,0x10001};
    return true;
}
static bool read_msr(void *ctx,uint32_t reg,uint64_t *v) {
    (void)ctx;
    *v=reg==0x277?1120986924038ull:reg==0x2ff?0x800:0;
    return true;
}
static uint64_t now(void *ctx) {(void)ctx;return ++ticks;}
#include "../kernel/src/drivers/pro121_flip_native.inc"

uint64_t service_window_test_irq_save(void) {bool old=irq;irq=false;return old?512:0;}
void service_window_test_irq_restore(uint64_t flags) {irq=!!flags;}
bool scheduler_io_begin(void) {assert(!irq && !held);return held=true;}
void scheduler_io_end(void) {assert(held && !irq);held=false;}
void scheduler_io_checkpoint(void) {
    assert(!irq && held && root==2 && !display_access_allowed() && !display_present_can_write(7));
    ++slices;
}
uint64_t timer_monotonic_us(void) {return ticks;}
bool timer_delay_us(uint64_t delay) {
    assert(!irq && held && root==1 && pipe_writable);
    ticks+=delay;
    pipe_a[0x1ac/4]=pipe_a[0x19c/4];
    pipe_a[0x40/4]++;
    pipe_a[0]=256;
    return true;
}
uint64_t vmm_current_address_space(void) {return root;}
uint64_t vmm_kernel_address_space(void) {return 1;}
void vmm_switch_address_space(uint64_t to) {assert(!irq);root=to;}
bool vmm_virt_to_phys(uint64_t va,uint64_t *pa) {
    assert(va==(uintptr_t)gop);*pa=FLIP_APERTURE;return true;
}
static unsigned slot(uint64_t r,uint64_t va) {
    assert(!irq && r==1 && root==1 && !(va&4095) && va>=FLIP_VA &&
           va-FLIP_VA<sizeof(simulated_aperture));
    return (va-FLIP_VA)/4096;
}
bool vmm_virt_to_phys_in_space(uint64_t r,uint64_t va,uint64_t *pa) {
    *pa=physical[slot(r,va)];return *pa!=0;
}
bool vmm_map_page_in_space(uint64_t r,uint64_t va,uint64_t pa,uint64_t flags) {
    unsigned i=slot(r,va);
    assert(!physical[i]);
    if(++attempts==fail_at)return false;
    if(i<4096) {
        assert(i<4000 && pa==0xb2200000ull+i*4096 && flags==((1ull<<63)|0x8a));
    } else {
        assert(flags==((1ull<<63)|0x18));
        if(i>=4103)assert(pa==(i<4112?0xc0800000ull:0xc0811000ull)+4096*((i-4103)%9));
    }
    physical[i]=pa;attributes[i]=flags;return true;
}
bool vmm_unmap_page_in_space(uint64_t r,uint64_t va,uint64_t *pa) {
    unsigned i=slot(r,va);
    assert(physical[i]);*pa=physical[i];physical[i]=0;return true;
}
bool vmm_protect_page_in_space(uint64_t r,uint64_t va,uint64_t flags) {
    assert(!irq && r==1 && va==(uintptr_t)pipe_a && display_access_pinned(&flip_hw.token));
    assert(flags==(FLIP_FLAGS|(pipe_writable?0:VMM_PAGE_WRITABLE)));
    pipe_writable=!pipe_writable;return true;
}
bool vmm_kernel_mmio_page_matches(uint64_t r,uint64_t va,uint64_t pa,unsigned bits,bool write) {
    return !irq && r==1 && va==(uintptr_t)pipe_a && pa==0xc0070000 && bits==39 && write==pipe_writable;
}
bool vmm_kernel_mmio_pat3_matches(uint64_t r,uint64_t va,uint64_t pa,unsigned bits,bool write) {
    unsigned i=slot(r,va);
    return !write && physical[i]==pa && bits==39 && attributes[i]==((1ull<<63)|0x18);
}
bool vmm_kernel_dma_alias(uint64_t r,uint64_t va,uint64_t pa,uint32_t n,unsigned bits,
                          struct vmm_alias_observation *a) {
    assert(r==1 && !irq && n==4000 && bits==39);
    if(va==(uintptr_t)gop)assert(pa==0xb0000000);
    else for(unsigned j=0;j<n;j++)assert(physical[slot(r,va)+j]==pa+4096*j);
    *a=(struct vmm_alias_observation){.no_execute=1,.leaf_sizes=1,.pat_index=5};
    return true;
}
uint64_t pmm_alloc_frames_tagged(uint64_t n,enum pmm_frame_tag tag) {
    assert(n==4000 && tag==PMM_FRAME_GENERAL);return (uintptr_t)calloc(n,4096);
}
void *pmm_phys_to_virt(uint64_t pa) {return (void *)(uintptr_t)pa;}
void pmm_free_frame_range(uint64_t pa,uint64_t n) {assert(n==4000);free((void *)(uintptr_t)pa);}
void console_set_graphics_framebuffer(struct limine_framebuffer *fb) {(void)fb;abort();}
void console_printf(const char *fmt,...) {(void)fmt;}
int backlight_pro121_percent(const struct display_access_token *token,unsigned v) {
    assert(display_access_pinned(token) && token->owner==0x121);return v;
}

static void check_released(void) {
    assert(!held && irq && !pipe_writable && !flip.fault && display_access_allowed() &&
           display_present_handoff_idle() && !display_present_available() && !flip.registered);
    for(unsigned i=0;i<4121;i++)assert(!physical[i]);
    assert(!scanout_boot_gate_held(&flip_hw,flip_hw.gate));
    assert(!scanout_interval_held(&flip_hw.interval,FLIP_BAR,FLIP_APERTURE,0x10000000,
                                 P121_RING_FENCE,flip_range));
}
static void refused(unsigned step) {
    assert(!flip_open() && flip.step==step && !flip.arms);
    check_released();
    memset(&flip_hw,0,sizeof(flip_hw));attempts=0;
}
int main(void) {
    struct limine_firmware_type_response efi={.firmware_type=LIMINE_FIRMWARE_TYPE_EFI64};
    struct limine_framebuffer fb={.address=gop,.width=2560,.height=1600,.pitch=10240,.bpp=32,
        .memory_model=LIMINE_FRAMEBUFFER_RGB,.red_mask_size=8,.green_mask_size=8,.blue_mask_size=8,
        .red_mask_shift=16,.green_mask_shift=8};
    struct pci_device gpu={.vendor_id=0x8086,.device_id=0x162b,.device=2,.class_code=3};
    assert(intel_boot_select(INTEL_BOOT_OBSERVER) && intel_boot_claim(INTEL_BOOT_OBSERVER,&gpu));
    upload.a=(struct adapter){1,&gpu};
    flip_layout.fb=&fb;
    struct x86_cache_io io={NULL,read_cpu,read_msr,now};
    assert(x86_cache_snapshot(&flip_layout.cache,&io));
    assert(scanout_interval_protect_boot_framebuffer(FLIP_BAR,FLIP_APERTURE,0x10000000,P121_RING_FENCE));
    well[0x400/4]=0xc0000000;pipe_a[0x180/4]=0x98000400;pipe_a[0x188/4]=10240;
    uint32_t *regs=(uint32_t *)FLIP_REG_VA;
    regs[0x1c/4]=0x09ff063f;regs[0x1000/4]=0x0a9f09ff;
    regs[0x100c/4]=regs[0x1010/4]=0x066d063f;
    regs[0x1400/4]=0x82010006;regs[0x1800/4]=0x00100001;regs[0x1840/4]=0x04000000;
    regs[0x2008/4]=0xc0000000;
    uint64_t *fence=(uint64_t *)(FLIP_REG_VA+6*4096);
    uint64_t *boot=(uint64_t *)(FLIP_REG_VA+7*4096);
    uint64_t *spare=(uint64_t *)(FLIP_REG_VA+16*4096);
    fence[0]=flip_layout.fence[0]=0x021ff04f00000001ull;
    for(unsigned i=0;i<PRO121_TOTAL;i++)boot[i]=flip_layout.boot[i]=0xa0001001ull+4096*i;
    for(unsigned i=0;i<P121_SPAN;i++)spare[i]=flip_layout.spare[i]=0xa2201001ull+4096*i;
    refused(1);flip_efi.response=&efi;
    flip_layout.cache.pat^=1;refused(3);flip_layout.cache.pat^=1;
    fail_at=16;refused(4);fail_at=4025;refused(5);fail_at=0;
    ++spare[4159];refused(7);--spare[4159];
    ++boot[4127];refused(7);--boot[4127];
    ++fence[31];refused(7);--fence[31];
    radio=false;refused(7);radio=true;
    ++regs[0x1400/4];refused(7);--regs[0x1400/4];
    assert(flip_open() && !display_access_allowed() && display_present_available());
    assert(display_present_can_mute(7) && !display_present_can_write(7));
    root=2;
    assert(display_present_begin(7) && display_present_active() && !display_present_begin(8));
    assert(display_present_brightness(7,40)==40);
    struct limine_framebuffer *stage=display_present_owned_staging(7);
    assert(stage && stage->address!=gop && !display_present_owned_staging(8));
    uint32_t *source=stage->address;
    source[2559]=123;display_present_damage(2559,0,1,1);
    assert(!display_present_frame(8) && display_present_frame(7));
    assert(((uint32_t *)FLIP_VA)[19*1024+127]==123 && !gop[2559]);
    source[2560]=456;display_present_damage(0,1,1,1);
    assert(display_present_frame(7) && gop[2559]==123 && gop[2560]==456 && slices);
    assert(display_present_end(7) && root==2 && !gop[2559] && !gop[2560]);
    root=1;
    assert(flip_close() && flip.restored && flip.frames==2 && flip.latched==6 && flip.arms==6);
    check_released();
    puts("pro121-flip: PASS native adapter replay, block partial setup, fenced Home session and cleanup");
}
