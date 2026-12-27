/* Explicit Pro12,1 Home image only. Cooperative EFI handoff assumes firmware
 * has finished drawing, devices use their own DMA buffers and SrvrOS has no
 * GT submitter. No GGTT edits. These reservations cannot isolate DMA or SMM. */
#include <srvros/display_access.h>
#include <srvros/display_present.h>
#include <srvros/backlight.h>
#include <srvros/service_window.h>
#include "pro121_flip.inc"

__attribute__((used,section(".limine_requests")))
static volatile struct limine_firmware_type_request flip_efi={.id=LIMINE_FIRMWARE_TYPE_REQUEST_ID};

#ifdef PRO121_FLIP_HOST_TEST
#define FLIP_VA ((uintptr_t)simulated_aperture)
#else
#define FLIP_VA 0xffffc00240000000ull
#endif
#define FLIP_REG_VA (FLIP_VA+0x1000000ull)
#define FLIP_BAR 0xc0000000ull
#define FLIP_APERTURE 0xb0000000ull
#define FLIP_FLAGS (VMM_PAGE_NO_EXECUTE|VMM_PAGE_CACHE_DISABLE)
/* Bit 7 selects the upper PAT entries on 4K leaves. Check WC slot 5 first. */
#define FLIP_WC (VMM_PAGE_NO_EXECUTE|VMM_PAGE_WRITABLE|VMM_PAGE_WRITE_THROUGH|(1ull<<7))
enum { FLIP_FIRST=FLIP_SPARE/4096, FLIP_TABLE_PAGES=9 };
_Static_assert((unsigned)FLIP_SPARE==P121_RING_FENCE && FLIP_FIRST+P121_SPAN<P121_RING_FIRST &&
               FLIP_FIRST%512==0 && PRO121_IMAGE*4096==FLIP_WORDS*4 &&
               (P121_SPAN+511)/512==FLIP_TABLE_PAGES,"fixed aperture layout");
static const uint32_t flip_pages[]={0x60000,0x6f000,0x7f000,0x71000,0x72000,0x43000,0x100000};
enum { FLIP_TABLE=sizeof(flip_pages)/sizeof(flip_pages[0]), FLIP_MAPS=FLIP_TABLE+2*FLIP_TABLE_PAGES };
static const struct scanout_space_range flip_range={FLIP_FIRST,P121_SPAN};
static struct {
    struct display_access_token token;
    struct scanout_interval interval;
    uint64_t root,serial,gate;
    unsigned maps,pixels;
    bool writable;
} flip_hw;

static uint64_t flip_page(unsigned i) {
    if(i<FLIP_TABLE)return FLIP_BAR+flip_pages[i];
    i-=FLIP_TABLE;
    unsigned index=(i>=FLIP_TABLE_PAGES?FLIP_FIRST:0)+(i%FLIP_TABLE_PAGES)*512;
    return FLIP_BAR+0x800000+8ull*index;
}
static uint32_t flip_read(unsigned reg) {
    uint64_t addr;
    if((reg&~4095u)==0x70000)addr=capture_page_va(&upload.a,UP_PIPE);
    else if((reg&~4095u)==0x45000)addr=capture_page_va(&upload.a,UP_WELL);
    else {
        unsigned i=0;
        while(i<FLIP_TABLE && flip_pages[i]!=(reg&~4095u))i++;
        if(i==FLIP_TABLE)return UINT32_MAX;
        addr=FLIP_REG_VA+4096ull*i;
    }
    return *(volatile const uint32_t *)(addr+(reg&4095));
}
static void flip_arm(uint32_t surface) {
    /* The only device register store in this backend. */
    *(volatile uint32_t *)(capture_page_va(&upload.a,UP_PIPE)+0x19c)=surface;
}
static bool flip_pipe(bool writable) {
    return vmm_kernel_mmio_page_matches(flip_hw.root,capture_page_va(&upload.a,UP_PIPE),
                                        FLIP_BAR+0x70000,39,writable);
}
static bool flip_guard(void) {
    return !flip.fault && flip_hw.writable && flip_hw.maps==FLIP_MAPS &&
        flip_hw.pixels==PRO121_IMAGE && vmm_current_address_space()==flip_hw.root &&
        display_access_pinned(&flip_hw.token) && p121_ring_held() &&
        scanout_boot_gate_held(&flip_hw,flip_hw.gate) && flip_hw.interval.serial==flip_hw.serial &&
        scanout_interval_held(&flip_hw.interval,FLIP_BAR,FLIP_APERTURE,0x10000000,
                              P121_RING_FENCE,flip_range) &&
        intel_boot_check(INTEL_BOOT_OBSERVER,upload.a.gpu) && flip_pipe(true) &&
        flip_read(0x70180)==0x98000400 && flip_read(0x70188)==FLIP_PITCH && !flip_read(0x701a4);
}
static bool flip_readers(void) {
    static const unsigned other[]={0x1b0,0x1bc,0x080,0x084,0x0ac,0x280,0x29c,0x2ac,0x2b0,0x2bc};
    if(flip_read(0x45400)!=0xc0000000 || flip_read(0x6001c)!=0x09ff063f ||
       flip_read(0x6f000)!=0x0a9f09ff || flip_read(0x6f00c)!=0x066d063f ||
       flip_read(0x6f010)!=0x066d063f || flip_read(0x6f400)!=0x82010006 ||
       flip_read(0x7f008)!=0xc0000000 || (flip_read(0x43208)>>31) ||
       flip_read(0x6f800)!=0x00100001 || flip_read(0x6f840)!=0x04000000)return false;
    for(unsigned i=0;i<3;i++) {
        unsigned base=0x70000+4096*i;
        if(i && (flip_read(base+0x180) || flip_read(base+0x19c) || flip_read(base+0x1ac)))return false;
        for(unsigned j=0;j<sizeof(other)/sizeof(other[0]);j++)
            if(flip_read(base+other[j]))return false;
    }
    return true;
}
static bool flip_aliases(void) {
    struct vmm_alias_observation a;
    unsigned m,p,e,checks;
    return vmm_kernel_dma_alias(flip_hw.root,(uintptr_t)flip.image[0],FLIP_APERTURE,
                                PRO121_IMAGE,39,&a) &&
           x86_cache_range(&flip_layout.cache,FLIP_APERTURE,PRO121_IMAGE,a.pat_index,
                           &m,&p,&e,&checks) && (e==1 || e==0) &&
           vmm_kernel_dma_alias(flip_hw.root,(uintptr_t)flip.image[1],FLIP_APERTURE+FLIP_SPARE,
                                PRO121_IMAGE,39,&a) && a.no_execute && a.leaf_sizes==1 && a.pat_index==5;
}
static bool flip_vectors(void) {
    if(!flip_guard() || !flip_aliases() || !upload_identity() || !bcm43602_exit_fenced() ||
       !upload_leaf(UP_WELL))return false;
    for(unsigned i=0;i<FLIP_MAPS;i++)
        if(!vmm_kernel_mmio_pat3_matches(flip_hw.root,FLIP_REG_VA+4096ull*i,flip_page(i),39,false))
            return false;
    if(!flip_readers())return false;
    volatile const uint64_t *fence=(volatile const uint64_t *)(FLIP_REG_VA+4096ull*(FLIP_TABLE-1));
    volatile const uint64_t *boot=(volatile const uint64_t *)(FLIP_REG_VA+4096ull*FLIP_TABLE);
    volatile const uint64_t *spare=boot+512*FLIP_TABLE_PAGES;
    for(unsigned i=0;i<INTEL_BACKING_FENCES;i++)if(fence[i]!=flip_layout.fence[i])return false;
    for(unsigned i=0;i<PRO121_TOTAL;i++)if(boot[i]!=flip_layout.boot[i])return false;
    for(unsigned i=0;i<P121_SPAN;i++)if(spare[i]!=flip_layout.spare[i])return false;
    return flip_guard();
}
static bool flip_prepare(uint64_t physical,uint32_t w,uint32_t h) {
    return physical==FLIP_APERTURE && w==FLIP_WIDTH && h==FLIP_HEIGHT &&
           flip_layout.fb->pitch==FLIP_PITCH && flip_vectors() && flip_live(0);
}
static int flip_brightness(unsigned v) {
    return backlight_pro121_percent(&flip_hw.token,v);
}
static const struct display_present_backend flip_backend={
    .prepare=flip_prepare,.available=flip_available,.active=flip_active,.begin=flip_begin,
    .frame=flip_frame,.end=flip_end,.damage=flip_damage,.set_checkpoint=flip_checkpoint,
    .brightness=flip_brightness
};

static bool flip_map(uint64_t va,uint64_t pa,uint64_t flags) {
    uint64_t old;
    return !vmm_virt_to_phys_in_space(flip_hw.root,va,&old) &&
        vmm_map_page_in_space(flip_hw.root,va,pa,flags);
}
static bool flip_unmap(uint64_t va,uint64_t pa) {
    uint64_t old;
    return vmm_virt_to_phys_in_space(flip_hw.root,va,&old) && old==pa &&
        vmm_unmap_page_in_space(flip_hw.root,va,&old) && old==pa &&
        !vmm_virt_to_phys_in_space(flip_hw.root,va,&old);
}
static bool flip_release(void) {
    if(flip.fault || flip.active || flip.front)return false;
    if(flip.registered) {
        if(!display_present_unprepare_owned(&flip_hw.token))return flip_fail();
        flip.registered=false;
    }
    if(flip_hw.writable) {
        if(!flip_pipe(true) || !vmm_protect_page_in_space(flip_hw.root,
            capture_page_va(&upload.a,UP_PIPE),FLIP_FLAGS) || !flip_pipe(false))return flip_fail();
        flip_hw.writable=false;
    }
    while(flip_hw.pixels) {
        unsigned i=flip_hw.pixels-1;
        if(!flip_unmap(FLIP_VA+4096ull*i,FLIP_APERTURE+FLIP_SPARE+4096ull*i))return flip_fail();
        --flip_hw.pixels;
    }
    while(flip_hw.maps) {
        unsigned i=flip_hw.maps-1;
        if(!flip_unmap(FLIP_REG_VA+4096ull*i,flip_page(i)))return flip_fail();
        --flip_hw.maps;
    }
    if(flip_hw.serial)scanout_interval_release(&flip_hw.interval);
    if(flip_hw.gate && !scanout_boot_gate_leave(&flip_hw,flip_hw.gate))return flip_fail();
    if(display_access_pinned(&flip_hw.token) && !display_access_unpin(&flip_hw.token))return flip_fail();
    if(display_access_held(&flip_hw.token) && !display_access_release(&flip_hw.token,true))return flip_fail();
    return true;
}
static bool flip_setup(void) {
    flip.step=1;
    const struct limine_firmware_type_response *efi=flip_efi.response;
    if(!efi || efi->revision || efi->firmware_type!=LIMINE_FIRMWARE_TYPE_EFI64 ||
       !upload_boot_ok || !flip_layout.fb || !upload_mode() || !upload_identity() ||
       !display_present_handoff_idle() || !display_access_acquire(0x121,&flip_hw.token))return false;
    flip_hw.root=upload.a.cr3;
    flip.step=2;
    if(!display_access_pin(&flip_hw.token))return false;
    flip_hw.gate=scanout_boot_gate_enter(&flip_hw,FLIP_BAR,FLIP_APERTURE,0x10000000,P121_RING_FENCE);
    if(!flip_hw.gate || !scanout_interval_claim(&flip_hw.interval,FLIP_BAR,FLIP_APERTURE,
        0x10000000,P121_RING_FENCE,flip_range))return false;
    flip_hw.serial=flip_hw.interval.serial;
    flip.step=3;
    const struct x86_cache_io io={NULL,read_cpu,read_msr,now};
    struct x86_cache_snapshot cache;
    unsigned m,p,e,checks;
    if(!x86_cache_snapshot(&cache,&io) || !x86_cache_equal(&cache,&flip_layout.cache) ||
       !x86_cache_range(&cache,FLIP_APERTURE+FLIP_SPARE,PRO121_IMAGE,5,&m,&p,&e,&checks) ||
       m || p!=1 || e!=1 || !checks)return false;
    flip.step=4;
    for(unsigned i=0;i<FLIP_MAPS;i++) {
        uint64_t pa=flip_page(i);
        if(!backing_range_reserved(pa,4096) || !x86_cache_page(&cache,pa,3,&m,&p,&e) ||
           p || e || !flip_map(FLIP_REG_VA+4096ull*i,pa,FLIP_FLAGS|VMM_PAGE_WRITE_THROUGH))
            return false;
        ++flip_hw.maps;
    }
    flip.step=5;
    for(unsigned i=0;i<PRO121_IMAGE;i++) {
        if(!flip_map(FLIP_VA+4096ull*i,FLIP_APERTURE+FLIP_SPARE+4096ull*i,FLIP_WC))return false;
        ++flip_hw.pixels;
    }
    flip.image[0]=flip_layout.fb->address;
    flip.image[1]=(volatile uint32_t *)FLIP_VA;
    flip.step=6;
    if(!flip_pipe(false) || !vmm_protect_page_in_space(flip_hw.root,capture_page_va(&upload.a,UP_PIPE),
                                                       FLIP_FLAGS|VMM_PAGE_WRITABLE))return false;
    flip_hw.writable=true;
    flip.step=7;
    if(!display_present_prepare_owned(flip_layout.fb,&flip_backend,&flip_hw.token))return false;
    flip.registered=true;
    return true;
}
static bool flip_open(void) {
    struct service_window window=service_window_begin();
    bool ok=flip_setup();
    if(!ok && !flip_release())flip.fault=true;
    service_window_end(window);
    return ok;
}
static bool flip_close(void) {
    struct service_window window=service_window_begin();
    bool ok=flip_release();
    service_window_end(window);
    console_printf("pro121-flip: frames=%u arms=%u latched=%u restored=%u fault=%u\n",
        flip.frames,flip.arms,flip.latched,(uint64_t)flip.restored,(uint64_t)flip.fault);
    console_printf("pro121-flip: step=%u tiles=%u missed=%u clean=%u\n",
        (uint64_t)flip.step,flip.tiles,flip.missed,(uint64_t)ok);
    return ok && flip.restored;
}
