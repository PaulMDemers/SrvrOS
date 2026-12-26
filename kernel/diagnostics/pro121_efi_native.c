#ifdef PRO121_CPU_PARK
#include "pro121_cpu.h"
#endif
/* Dedicated Pro EFI observer. Never enter normal driver or console startup. */
#include "pro121_efi_snapshot.h"
#include "pro121_efi_return.h"
#ifdef PRO121_WAKE_SURVEY
#include "pro121_efi_wake.h"
#endif
#include "../src/drivers/pro121_dma_audit.h"
#include <srvros/bootlog.h>
#include "../src/drivers/bcm43602_probe.h"
#ifdef PRO121_VTD_PAIR
#include "pro121_efi_pair.h"
#endif
#include <limine.h>
#include <srvros/acpi.h>
#include <srvros/arch.h>
#include <srvros/console.h>
#include <srvros/halt.h>
#include <srvros/heap.h>
#include <srvros/intel_bdw_bcs_port.h>
#include <srvros/intel_boot_claim.h>
#include <srvros/laptop_probe.h>
#include <srvros/pmm.h>
#include <srvros/timer.h>
#include <srvros/vmm.h>

extern volatile uint64_t limine_base_revision[];
extern volatile struct limine_memmap_request memmap_request;
extern volatile struct limine_hhdm_request hhdm_request;
extern volatile struct limine_rsdp_request rsdp_request;
extern volatile struct limine_executable_cmdline_request executable_cmdline_request;

#ifdef PRO121_EFI_HOST_TEST
static _Alignas(4096) uint32_t simulated[1024];
#define WINDOW ((uintptr_t)simulated)
#else
#define WINDOW 0xffffc001f5100000ull
#endif
#define BAR 0xc0000000ull
static const struct pci_device *gpu;
static uint64_t root;
static unsigned opened,closed;
static bool retained;

static uint64_t msr(unsigned index) {
    uint32_t lo,hi;
    __asm__ volatile("lfence; rdmsr; lfence":"=a"(lo),"=d"(hi):"c"(index):"memory");
    return ((uint64_t)hi<<32)|lo;
}
static bool cpu(uint32_t *id,uint32_t *smi) {
    uint32_t a,b,c,d;
#define LEAF(n) __asm__ volatile("cpuid":"=a"(a),"=b"(b),"=c"(c),"=d"(d):"a"(n),"c"(0):"memory")
    LEAF(0);
    if (a<1 || b!=0x756e6547 || d!=0x49656e69 || c!=0x6c65746e) return false;
    LEAF(1);
    if (a!=0x306d4 || (c>>31) || !(d&32) || !(d&(1u<<16))) return false;
    *id=b>>24;
    LEAF(0x80000000u);
    if (a<0x80000008u) return false;
    LEAF(0x80000008u);
    if ((a&255)!=39) return false;
#undef LEAF
    *smi=(uint32_t)msr(0x34);
    return ((msr(0x277)>>24)&255)==0 && (msr(0xc0000080)&(1u<<11));
}
static uint32_t config(unsigned off) {
    return pci_read_config32(gpu,(uint8_t)off);
}
static bool device_memory(void) {
    const struct limine_memmap_response *m=memmap_request.response;
    if (!m || !m->entries || !m->entry_count || m->entry_count>4096) return false;
    for (uint64_t i=0;i<m->entry_count;i++) {
        const struct limine_memmap_entry *e=m->entries[i];
        if (!e || !e->length || e->base>UINT64_MAX-e->length) return false;
        if (e->base<BAR+0x1000000 && BAR<e->base+e->length && e->type!=LIMINE_MEMMAP_RESERVED)
            return false;
    }
    return true;
}
static bool admitted(void) {
    return !retained && vmm_diagnostic_sole_kernel_root(root) &&
        intel_boot_check(INTEL_BOOT_OBSERVER,gpu) && intel_bdw_bcs_port_sealed() &&
        config(0)==0x162b8086 && config(0x2c)==0x013f106b &&
        (config(4)&65535)==7 && (config(0x50)&65535)==0x2c1 && config(0x10)==BAR+4 && !config(0x14);
}

static bool allowed(unsigned offset,unsigned count) {
    if (offset>=0x800000 && offset<0x1000000) return !(offset&4095) && count==1024;
    if (offset==0x100000) return count==64;
    if (count!=1) return false;
    switch (offset) {
#ifdef PRO121_WAKE_SURVEY
    case PRO121_WAKE_REQ:case PRO121_WAKE_ACK:return true;
#endif
    case 0x6001c:case 0x70180:case 0x70188:case 0x7019c:
    case 0x701a4:case 0x701ac:case 0x71180:case 0x72180:return true;
    default:return false;
    }
}
static bool words(unsigned offset,unsigned count,uint32_t *out) {
    uint64_t previous;
    if (!allowed(offset,count) || !admitted() ||
        vmm_virt_to_phys_in_space(root,WINDOW,&previous)) return false;
    uint64_t pa=BAR+(offset&~4095u);
    const uint64_t flags=VMM_PAGE_NO_EXECUTE|VMM_PAGE_CACHE_DISABLE|VMM_PAGE_WRITE_THROUGH;
    if (!vmm_map_page_in_space(root,WINDOW,pa,flags)) {
        retained=vmm_virt_to_phys_in_space(root,WINDOW,&previous);
        return false;
    }
    opened++;
    bool ok=vmm_kernel_mmio_pat3_matches(root,WINDOW,pa,39,false);
    if (ok) {
        const volatile uint32_t *p=(const volatile uint32_t *)(WINDOW+(offset&4095));
        for (unsigned i=0;i<count;i++) out[i]=p[i];
        __asm__ volatile("lfence":::"memory");
        ok=vmm_kernel_mmio_pat3_matches(root,WINDOW,pa,39,false);
    }
    if (!vmm_diagnostic_sole_kernel_root(root) ||
        !vmm_virt_to_phys_in_space(root,WINDOW,&previous) || previous!=pa ||
        !vmm_unmap_page_in_space(root,WINDOW,&previous) || previous!=pa ||
        vmm_virt_to_phys_in_space(root,WINDOW,&previous)) {
        retained=true;
        return false;
    }
    closed++;
    return ok && admitted();
}
static const struct pro121_reader hardware={cpu,config,words,false};

static bool recipe(uint64_t release) {
    const struct limine_executable_cmdline_response *r=executable_cmdline_request.response;
#ifdef PRO121_VTD_PAIR
    static const char required[]="srvros.storage=ram srvros.pro121-efi=observe srvros.pro121-vtd=compare srvros.workspace-volume=8adf57e0 srvros.pro121-return=once srvros.desktop-release=";
#elif defined(PRO121_ALL)
    static const char required[]="srvros.storage=ram srvros.pro121-efi=observe srvros.pro121-park=once srvros.pro121-cpu-wake=all4 srvros.workspace-volume=8adf57e0 srvros.pro121-return=once srvros.desktop-release=";
#elif defined(PRO121_RTC)
    static const char required[]="srvros.storage=ram srvros.pro121-efi=observe srvros.pro121-park=once srvros.pro121-cpu-wake=rtc srvros.workspace-volume=8adf57e0 srvros.pro121-return=once srvros.desktop-release=";
#elif defined(PRO121_CPU_PAIR)
    static const char required[]="srvros.storage=ram srvros.pro121-efi=observe srvros.pro121-park=once srvros.pro121-cpu-wake=pair32 srvros.workspace-volume=8adf57e0 srvros.pro121-return=once srvros.desktop-release=";
#elif defined(PRO121_CPU_CYCLES)
    static const char required[]="srvros.storage=ram srvros.pro121-efi=observe srvros.pro121-park=once srvros.pro121-cpu-wake=cycles32 srvros.workspace-volume=8adf57e0 srvros.pro121-return=once srvros.desktop-release=";
#elif defined(PRO121_CPU_WAKE)
    static const char required[]="srvros.storage=ram srvros.pro121-efi=observe srvros.pro121-park=once srvros.pro121-cpu-wake=once srvros.workspace-volume=8adf57e0 srvros.pro121-return=once srvros.desktop-release=";
#elif defined(PRO121_PEER_C3)
    static const char required[]="srvros.storage=ram srvros.pro121-efi=observe srvros.pro121-park=once srvros.pro121-peer=c3 srvros.workspace-volume=8adf57e0 srvros.pro121-return=once srvros.desktop-release=";
#elif defined(PRO121_PARKED_POWER)
    static const char required[]="srvros.storage=ram srvros.pro121-efi=observe srvros.pro121-park=once srvros.pro121-residency=read-only srvros.workspace-volume=8adf57e0 srvros.pro121-return=once srvros.desktop-release=";
#elif defined(PRO121_CPU_PARK)
    static const char required[]="srvros.storage=ram srvros.pro121-efi=observe srvros.pro121-park=once srvros.workspace-volume=8adf57e0 srvros.pro121-return=once srvros.desktop-release=";
#else
    static const char required[]="srvros.storage=ram srvros.pro121-efi=observe srvros.workspace-volume=8adf57e0 srvros.pro121-return=once srvros.desktop-release=";
#endif
    if (!r || r->revision || !r->cmdline) return false;
    const char *text=r->cmdline;
    for (unsigned i=0;i<sizeof(required)-1;i++) if (*text++!=required[i]) return false;
    for (unsigned i=0;i<16;i++)
        if (*text++!="0123456789abcdef"[(release>>(60-4*i))&15]) return false;
    return !*text;
}
static bool prepare_platform(void) {
    acpi_init(rsdp_request.response->address);
    heap_init();
    if (!timer_reference_init()) return false;
    pci_init();
    if (!laptop_pro121_identity() || !intel_boot_select(INTEL_BOOT_OBSERVER)) return false;
    for (uint64_t i=0;i<pci_device_count();i++) {
        const struct pci_device *p=pci_device_at(i);
        if (p && !p->bus && p->device==2 && !p->function) {
            if (gpu) return false;
            gpu=p;
        }
    }
    if (!gpu || !intel_boot_claim(INTEL_BOOT_OBSERVER,gpu) ||
        !intel_bdw_bcs_port_seal() || !device_memory()) return false;
    /* Existing inventory fence only. Never start firmware or activate translation. */
    bcm43602_inventory(false,false,BCM43602_ENGINES);
    root=vmm_kernel_address_space();
    return root && bcm43602_engine_fenced() && admitted();
}

/* The normal desktop exit audit includes a running HDA driver. This
 * diagnostic starts only USB. Require it to account for every DMA frame. */
static uint64_t frames[768];
static unsigned frame_count;
static bool usb_range(uint64_t pa,uint64_t count) {
    if (!pa || (pa&4095) || !count || count>768-frame_count ||
        pa>(1ull<<39)-count*4096 || !pmm_frames_have_tag(pa,count,PMM_FRAME_DMA)) return false;
    for (unsigned i=0;i<count;i++,pa+=4096) {
        for (unsigned j=0;j<frame_count;j++) if (frames[j]==pa) return false;
        frames[frame_count++]=pa;
    }
    return true;
}
static bool platform_safe(bool usb) {
    if (!bcm43602_engine_fenced() || retained || opened!=closed) return false;
    uint64_t flags;
    __asm__ volatile("pushfq; popq %0; cli":"=r"(flags)::"memory");
    uint64_t before=pmm_tagged_frames(PMM_FRAME_DMA);
    frame_count=0;
    bool ok=admitted() && (usb ? pro121_xhci_pages(usb_range) : !before) &&
            before==frame_count && before==pmm_tagged_frames(PMM_FRAME_DMA);
    if (flags&(1ull<<9)) __asm__ volatile("sti":::"memory");
    return ok;
}

static bool return_safe(bool usb) {
#ifdef PRO121_CPU_PARK
    if (!pro121_cpu_safe()) return false;
#endif
    return platform_safe(usb);
}

#ifdef PRO121_VTD_PAIR
// Attach the standard text console only on a terminal failure and only
// to the already mapped Pro panel. No modeset or new display mapping.
static void failure_console(void) {
    extern volatile struct limine_framebuffer_request framebuffer_request;
    const struct limine_framebuffer_response *r=framebuffer_request.response;
    if (!root || !gpu || !admitted() || config(0x18)!=0xb000000c || config(0x1c) ||
        !r || r->framebuffer_count!=1 || !r->framebuffers || !r->framebuffers[0]) return;
    struct limine_framebuffer *f=r->framebuffers[0];
    if (f->width!=2560 || f->height!=1600 || f->pitch!=10240 || f->bpp!=32 ||
        !vmm_diagnostic_contiguous_kernel_range(root,(uintptr_t)f->address,0xb0000000,4000))return;
    console_init_scaled(f,2);
}
#endif

/* Retain the RAM summary even when persistent reporting is unsafe. */
volatile struct {
    unsigned status, maps, unmaps, uncertain;
} pro121_efi_report;
_Noreturn void pro121_efi_native_start(void) {
    if (!LIMINE_BASE_REVISION_SUPPORTED(limine_base_revision) ||
        !hhdm_request.response || !memmap_request.response || !rsdp_request.response) halt_forever();
    uint64_t release=pro121_loader_release();
    if (!release || !recipe(release) || !bootlog_extend_capture()) halt_forever();
    arch_init();
    console_printf("cmdline: %s\n",executable_cmdline_request.response->cmdline);
    pmm_init(memmap_request.response,hhdm_request.response->offset);
    vmm_init();
    struct pro121_efi_expected x={0};
    if (!cpu(&x.cpu,&x.smi)) halt_forever();
    enum pro121_efi_result result=pro121_efi_begin(&x,pro121_ticks());
    bool surveyed=false;
#ifdef PRO121_VTD_PAIR
    uint32_t before_id,before_smi;
    bool platform=result==PRO121_EFI_READY && cpu(&before_id,&before_smi) &&
        before_id==x.cpu && before_smi==x.smi && prepare_platform() && pro121_pair_ready();
#else
    bool platform=prepare_platform();
#endif
    if (result==PRO121_EFI_READY) {
        result=PRO121_EFI_LIVE;
        unsigned windows=4123;
#ifdef PRO121_WAKE_SURVEY
        platform=platform && admitted() && bcm43602_engine_fenced() && pro121_kernel_wake(&hardware);
        windows+=4;
#endif
        if (platform && pro121_collect(&hardware,&x) && opened==windows &&
            opened==closed && admitted() && bcm43602_engine_fenced()) {
            surveyed=true;
            result=pro121_efi_import(&x,pro121_ticks());
            uint32_t id,smi;
            if (!cpu(&id,&smi) || id!=x.cpu || smi!=x.smi) result=PRO121_EFI_BINDING;
        }
    }
    pro121_efi_report.maps=opened;
    pro121_efi_report.unmaps=closed;
    pro121_efi_report.uncertain=retained;
    pro121_efi_report.status=result+1;
    const struct pro121_receipt receipt={
        .result=result,.expected=&x,.release=release,.opened=opened,.closed=closed,
        .uncertain=retained,.surveyed=surveyed
    };
#ifdef PRO121_CPU_PARK
    if (!platform || !platform_safe(false) || release!=pro121_loader_release()) halt_forever();
    pro121_cpu_run(result==PRO121_EFI_CONSISTENT);
#endif
#ifdef PRO121_VTD_PAIR
    if (result!=PRO121_EFI_CONSISTENT) platform=false;
#endif
    if (platform && release==pro121_loader_release() && pro121_save_receipt(&receipt,return_safe))
        arch_reboot_unattended();
#ifdef PRO121_VTD_PAIR
    __asm__ volatile("cli":::"memory");
    failure_console();
    console_write("PRO HALTED - VT-d comparison incomplete. Photograph this screen.\n");
    pro121_pair_print();
    console_printf("pro121-vtd: import=%u platform=%u\n",(uint64_t)result,(uint64_t)platform);
    console_sync();
#endif
    console_write("pro121-efi-return: unsafe or incomplete, stopped before reset\n");
    halt_forever();
}
