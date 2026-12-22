#ifdef PRO121_CPU_PARK
#include "pro121_cpu.h"
#endif
/* Dedicated Pro EFI observer. Never enter normal driver or console startup. */
#include "pro121_efi_snapshot.h"
#ifdef PRO121_AUX
#include "pro121_aux.h"
#endif
#ifdef PRO121_FIRST
#include "pro121_first.h"
#include "../src/drivers/pro121_display.h"
extern volatile struct limine_framebuffer_request framebuffer_request;
#endif
#include "pro121_efi_return.h"
#include "../src/drivers/pro121_dma_audit.h"
#include <srvros/bootlog.h>
#include "../src/drivers/bcm43602_probe.h"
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
#ifdef PRO121_AUX
    if (pro121_aux_offset(offset)) return true;
#endif
    switch (offset) {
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
#ifdef PRO121_AUX
    static const char required[]=PRO121_AUX_PREFIX;
#elif defined(PRO121_FIRST)
    static const char required[]=PRO121_FIRST_PREFIX;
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

#ifdef PRO121_PSR_DRY
#include "pro121_psr_observer.h"
struct psr_reservation pro121_psr_slot;
static bool psr_safe(void) {
    return opened==closed && admitted() && bcm43602_engine_fenced();
}
#endif

#ifdef PRO121_ROUTING
#include "pro121_efi_routing.h"
static const struct pci_device *route_devices[ROUTE_DEVICES];
static bool route_bind(void) {
    const struct srv_acpi_mcfg_allocation *m=acpi_mcfg_allocation_at(0);
    const char *backend=pci_config_backend_name();
    if (acpi_mcfg_allocation_count()!=1 || !m || !m->present || m->pci_segment ||
        m->start_bus || m->base_address!=0xe0000000 ||
        !backend || backend[0]!='e' || backend[1]!='c' || backend[2]!='a' ||
        backend[3]!='m' || backend[4]) return false;
    for (uint64_t k=0;k<pci_device_count();k++) {
        const struct pci_device *p=pci_device_at(k);
        if (!p || p->function>7 || p->device>31) return false;
        if (p->bus) continue;
        unsigned i=0;
        while (i<ROUTE_DEVICES && route_specs[i].devfn!=8u*p->device+p->function) i++;
        if (i==ROUTE_DEVICES) {
            if (p->class_code==6 && p->subclass==4) return false;
            continue;
        }
        if (route_devices[i] || p->vendor_id!=0x8086 || p->device_id!=route_specs[i].id)
            return false;
        route_devices[i]=p;
    }
    for (unsigned i=0;i<ROUTE_DEVICES;i++) if (!route_devices[i]) return false;
    return route_devices[1]==gpu;
}
static uint32_t route_config(unsigned i,unsigned off) {
    return pci_read_config32(route_devices[i],(uint8_t)off);
}
static bool route_guard(const struct pro121_efi_expected *x) {
    uint32_t id,smi;
    return platform_safe(false) && cpu(&id,&smi) && x->cpu==id && x->smi==smi;
}
#endif

static bool return_safe(bool usb) {
#ifdef PRO121_CPU_PARK
    if (!pro121_cpu_safe()) return false;
#endif
    return platform_safe(usb);
}

#ifdef PRO121_FIRST
static const struct pro121_efi_expected *binding;
static bool same_table;
bool pro121_first_match(const uint64_t *table,unsigned count) {
    same_table=binding && !same_table && pro121_table_equal(table,count);
    return same_table;
}
static bool bound_platform(void);
bool pro121_first_ready(void) {
    return bound_platform() && same_table && platform_safe(false) && recipe(binding->release) &&
        pro121_efi_import(binding,pro121_ticks())==PRO121_EFI_CONSISTENT;
}
static bool bound_platform(void) {
    uint32_t id,smi;
    return binding && cpu(&id,&smi) && binding->cpu==id && binding->smi==smi &&
        bcm43602_engine_fenced() && admitted();
}
static void first_sample(const struct pro121_efi_expected *x) {
    binding=x;
    if (bound_platform() && platform_safe(false) && x->loader.base==0xb0000000 &&
        x->loader.width==2560 && x->loader.height==1600 && x->loader.pitch==10240) {
        console_printf("pro121-first: start=%u imported=%u\n",x->nonce,pro121_ticks());
        pro121_display_observe(framebuffer_request.response->framebuffers[0],
                               laptop_pro121_identity,bcm43602_engine_fenced,true,true);
        console_printf("pro121-first: end=%u same_table=%u bound=%u\n",pro121_ticks(),
                       (uint64_t)same_table,(uint64_t)pro121_first_ready());
    }
    binding=NULL;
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
    bool platform=prepare_platform();
    if (result==PRO121_EFI_READY) {
        result=PRO121_EFI_LIVE;
        if (platform && pro121_collect(&hardware,&x) && opened==4123 &&
            opened==closed && admitted() && bcm43602_engine_fenced()) {
            surveyed=true;
            result=pro121_efi_import(&x,pro121_ticks());
            uint32_t id,smi;
            if (!cpu(&id,&smi) || id!=x.cpu || smi!=x.smi) result=PRO121_EFI_BINDING;
        }
    }
#ifdef PRO121_FIRST
    if (result==PRO121_EFI_CONSISTENT && surveyed) first_sample(&x);
#endif
    const unsigned survey_maps=opened,survey_unmaps=closed;
#ifdef PRO121_AUX
    if (result==PRO121_EFI_CONSISTENT && surveyed) {
        struct pro121_aux a={0};
#ifdef PRO121_ROUTING
        static struct route_snapshot pair[2];
        bool routed=route_guard(&x) && route_bind() && route_sample(&pair[0],route_config) &&
                    route_guard(&x);
#endif
        bool complete=x.loader.base==0xb0000000 && x.loader.width==2560 &&
            x.loader.height==1600 && x.loader.pitch==10240 && platform_safe(false) &&
            pro121_aux_collect(&hardware,&x,&a) && opened-survey_maps==PRO121_AUX_MAPS &&
            closed==opened && platform_safe(false) &&
            pro121_efi_import(&x,pro121_ticks())==PRO121_EFI_CONSISTENT;
#ifdef PRO121_ROUTING
        routed=routed && complete && route_guard(&x) && route_sample(&pair[1],route_config) &&
               route_guard(&x) && pro121_efi_import(&x,pro121_ticks())==PRO121_EFI_CONSISTENT;
        route_log(pair,routed,false);
#endif
        pro121_aux_log(&x,&a,opened-survey_maps,closed-survey_unmaps,complete);
#ifdef PRO121_PSR_DRY
        static struct psr_trace trace;
        struct psr_observer observer={&hardware,&x,psr_safe,&trace};
        unsigned before=opened,prior_closed=closed;
        bool baseline=psr_baseline(&a,x.observed,opened-survey_maps,
                                   closed-survey_unmaps,complete);
        bool quiet=baseline && psr_observe(&observer) && opened-before==PSR_OBSERVATIONS &&
            closed==opened && platform_safe(false) &&
            pro121_efi_import(&x,pro121_ticks())==PRO121_EFI_CONSISTENT;
        for (unsigned i=0;i<trace.count;i++)
            console_printf("pro121-psr-read: n=%u offset=%u value=%u\n",
                           (uint64_t)i,(uint64_t)trace.row[i].offset,(uint64_t)trace.row[i].value);
        console_printf("pro121-psr: baseline=%u quiet=%u maps=%u unmaps=%u writes=0 grants=0\n",
                       (uint64_t)baseline,(uint64_t)quiet,(uint64_t)(opened-before),
                       (uint64_t)(closed-prior_closed));
#endif
    }
#endif
    pro121_efi_report.maps=opened;
    pro121_efi_report.unmaps=closed;
    pro121_efi_report.uncertain=retained;
    pro121_efi_report.status=result+1;
    const struct pro121_receipt receipt={
        .result=result,.expected=&x,.release=release,.opened=survey_maps,.closed=survey_unmaps,
        .uncertain=retained,.surveyed=surveyed
    };
#ifdef PRO121_CPU_PARK
    if (!platform || !platform_safe(false) || release!=pro121_loader_release()) halt_forever();
    pro121_cpu_run(result==PRO121_EFI_CONSISTENT);
#endif
    if (platform && release==pro121_loader_release() && pro121_save_receipt(&receipt,return_safe))
        arch_reboot_unattended();
    console_write("pro121-efi-return: unsafe or incomplete, stopped before reset\n");
    halt_forever();
}
