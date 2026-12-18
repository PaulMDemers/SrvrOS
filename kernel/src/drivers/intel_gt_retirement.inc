/* Broadwell Air. Observe the firmware paths and requester inventory under the
 * original device owner. No writes to SMI control/status or OpRegion. */
#include <srvros/intel_peer_pci_hold.h>
#include <srvros/intel_peer_dma_tables.h>
#ifndef SRVROS_INTEL_DISPLAY_HOST_TEST
#include "../arch/x86_64/io.h"
#endif

static struct {
    struct intel_peer_pci_hold pci;
    struct intel_peer_pci_function baseline[INTEL_AIR7_2_PCI_FUNCTIONS];
    uint32_t status, masters;
    unsigned firmware, inventories, me_checks;
    bool sampling;
} gt_retirement;

#ifdef SRVROS_INTEL_GT_SEED_DMA
/* Intel 330835 sections 2.14, 3.1.19-20, 3.1.30-31. DMI VCm bypasses
 * VT-d. Require the locked Air segment and CPU remap from peer-plan. */
static bool seed_me_decode(void)
{
    static const unsigned offsets[]={0x70,0x78,0x90,0x98};
#ifdef SRVROS_AIR71_SCANOUT
    /* 4 GiB Air7,1. Locked remap covers 0x100000000 through 0x16effffff.
     * The ME segment below 4 GiB is outside the low memory reservations. */
    static const uint64_t expected[]={0xff000000ull,0x7fff000c00ull,0x100000001ull,0x16ef00001ull};
#else
    static const uint64_t expected[]={0x1ff000000ull,0x7fff000c00ull,0x1ff000001ull,0x26ef00001ull};
#endif
#ifndef SRVROS_INTEL_DISPLAY_HOST_TEST
    const struct pci_device *host=pci_device_at(0);
    if (!host || host->bus || host->device || host->function ||
        pci_read_config32(host,0)!=0x16048086) return false;
#endif
    for (unsigned i=0;i<4;++i) {
        unsigned off=offsets[i];
#ifdef SRVROS_INTEL_DISPLAY_HOST_TEST
        uint32_t high=intel_display_test_me(3*i,off+4);
        uint32_t low=intel_display_test_me(3*i+1,off);
        uint32_t after=intel_display_test_me(3*i+2,off+4);
#else
        uint32_t high=pci_read_config32(host,off+4);
        uint32_t low=pci_read_config32(host,off);
        uint32_t after=pci_read_config32(host,off+4);
#endif
        if (after!=high || (((uint64_t)high<<32)|low)!=expected[i]) return false;
    }
    ++gt_retirement.me_checks;
    return true;
}
#endif

/* Verify both the system-agent decode and the PCI BARs before relying
 * on the locked BGSM page and the out-of-aperture render addresses. */
static bool gt_render_decode(void)
{
    if (result.mmio_base!=0xc0000000 || window_result.aperture_base!=0xb0000000 ||
        window_result.aperture_bytes!=0x10000000 || backing.ggtt_bytes!=0x800000 ||
        BOOT_GPU_COMMAND_FIRST*4096ull!=window_result.aperture_bytes ||
        GT_RENDER_BAR!=result.mmio_base+BOOT_GPU_COMMAND_PTE) return false;
    uint32_t words[12];
#ifdef SRVROS_INTEL_DISPLAY_HOST_TEST
    intel_display_test_render_decode(gt_retirement.firmware,words);
#else
    const struct pci_device *host=pci_device_at(0), *gpu=gt_bootstrap_native.a->fw.gt.a.common.gpu;
    if (!host || host->bus || host->device || host->function || !gpu ||
        gpu->bus || gpu->device!=2 || gpu->function) return false;
    static const uint8_t sa_regs[]={0,0x50,0xb0,0xb4,0xbc};
    static const uint8_t igd_regs[]={0x50,0x5c,0x10,0x14,0x18,0x1c};
    for (unsigned i=0;i<5;++i) words[i]=pci_read_config32(host,sa_regs[i]);
    for (unsigned i=0;i<6;++i) words[i+5]=pci_read_config32(gpu,igd_regs[i]);
    words[11]=pci_read_config8(gpu,0x62)&31u;
#endif
    return words[0]==0x16048086 && words[1]==0x2c1 && words[2]==0x8c000001 &&
        words[3]==0x8b800001 && (words[3]&~1u)+BOOT_GPU_COMMAND_FIRST*8ull==GT_RENDER_TABLE &&
        words[4]==0x90000001 && words[5]==words[1] && words[6]==words[2] &&
        words[7]==0xc0000004 && !words[8] && words[9]==0xb000000c && !words[10] && words[11]==1;
}

static bool gt_device_firmware(void)
{
    if (gt_device.stage<DEVICE_CLAIMED || gt_device.stage>DEVICE_REOPENING ||
        !gt_device_identity() || !gt_render_held() || !bootstrap_tick() ||
        !bootstrap_smi_check(BOOT_SMI_TRANSLATION) || !gt_render_decode()) return false;
#ifdef SRVROS_INTEL_GT_SEED_DMA
    if (!seed_me_decode()) return false;
#endif
    uint32_t asls,swsci,pmcon,enable,status;
#ifdef SRVROS_INTEL_DISPLAY_HOST_TEST
    if (!intel_display_test_firmware_route(gt_retirement.firmware,&asls,&swsci,&pmcon,&enable,&status))
        return false;
#else
    const struct adapter *a=&gt_bootstrap_native.a->fw.gt.a.common;
    const struct pci_device *pch=a->pch;
    if (!pch || pch->bus || pch->device!=31 || pch->function ||
        pci_read_config32(pch,0)!=0x9cc38086u || pci_read_config8(pch,8)!=3 ||
        pci_read_config32(pch,0x40)!=0x1801 || pci_read_config8(pch,0x44)!=0x80 ||
        pci_read_config32(pch,0xf0)!=0xfed1c001u) return false;
    asls=pci_read_config32(a->gpu,0xfc);
    swsci=pci_read_config32(a->gpu,0xe8);
    pmcon=pci_read_config16(pch,0xa0);
    enable=inl(0x1830);
    status=inl(0x1834);
    if (pci_read_config32(pch,0x40)!=0x1801 || pci_read_config8(pch,0x44)!=0x80 ||
        pci_read_config16(pch,0xa0)!=pmcon || inl(0x1830)!=enable) return false;
#endif
    if (asls!=AIR_OPREGION_ASLS || swsci!=0x8000 || pmcon!=0x12e4 || enable!=0x33 ||
        status==UINT32_MAX || (gt_retirement.firmware && status!=gt_retirement.status) ||
        !bootstrap_smi_check(BOOT_SMI_TRANSLATION) || !gt_device_identity() || !bootstrap_tick())
        return false;
    gt_retirement.status=status;
    ++gt_retirement.firmware;
    return true;
}

static bool gt_inventory_guard(void *ctx,const struct intel_peer_pci_hold *h)
{
    return ctx==&gt_retirement && h==&gt_retirement.pci && gt_retirement.sampling &&
        gt_peer_owner() && gt_render_held() && bootstrap_tick();
}

static uint64_t gt_inventory_now(void *ctx)
{
    return ctx==&gt_retirement && bootstrap_tick() ? gt_bootstrap_native.last : 0;
}

static bool gt_inventory_matches(unsigned i,const struct intel_peer_pci_function *f)
{
    if (i>=INTEL_AIR7_2_PCI_FUNCTIONS || !gt_retirement.inventories) return false;
    const struct intel_peer_pci_function *saved=&gt_retirement.baseline[i];
    unsigned command=i==1 && independent_reopened ? 7u : saved->command;
#ifdef SRVROS_INTEL_GT_EARLY
    if (i>=16) command&=~4u;
#endif
    return f->identity==saved->identity && f->requester==saved->requester &&
        f->header==saved->header && f->command==command;
}

static bool gt_inventory_read(void *ctx,unsigned i,struct intel_peer_pci_function *f)
{
    if (i>=INTEL_AIR7_2_PCI_FUNCTIONS || !gt_inventory_guard(ctx,&gt_retirement.pci)) return false;
#ifdef SRVROS_INTEL_DISPLAY_HOST_TEST
    if (!intel_display_test_render_peer(i,f)) return false;
#else
    const struct pci_device *dev=pci_device_at(i);
    if (!dev || pci_device_count()!=INTEL_AIR7_2_PCI_FUNCTIONS) return false;
    *f=(struct intel_peer_pci_function){pci_read_config32(dev,0),
        (dev->bus<<8)|(dev->device<<3)|dev->function,pci_read_config16(dev,4),pci_read_config8(dev,14)};
#endif
    if (i==1 && f->command!=(independent_reopened ? 7u : 3u)) return false;
    return !gt_retirement.inventories || gt_inventory_matches(i,f);
}

/* Snapshot before the peer request, after graphics retirement and after
 * reopening. Two more inventories cover the bank and translation checks. */
static bool gt_inventory_sample(unsigned phase)
{
    struct intel_peer_pci_io io={.context=&gt_retirement,.guard=gt_inventory_guard,
        .read=gt_inventory_read,.now=gt_inventory_now};
    uint32_t masters;
    if (phase>2+GT_EXTRA_INVENTORY || phase!=gt_retirement.inventories || gt_retirement.sampling ||
        independent_reopened!=(phase==2+GT_EXTRA_INVENTORY) || !gt_peer_owner() || !bootstrap_tick() ||
        gt_bootstrap_native.last>UINT64_MAX-BDW_BOOT_PHASE_US) return false;
    uint32_t expected=gt_retirement.masters;
#ifdef SRVROS_INTEL_GT_EARLY
    expected&=0xffffu;
#endif
    gt_retirement.sampling=true;
    if (!gt_observe_peers(&gt_retirement.pci,io,INTEL_AIR7_2_PCI_FUNCTIONS,
            gt_bootstrap_native.last+BDW_BOOT_PHASE_US,&masters,phase ? NULL : gt_retirement.baseline) ||
        (phase && masters!=expected) || !bootstrap_smi_check(BOOT_SMI_ENGINE) ||
        !bootstrap_guard() || !gt_peer_owner()) return false;
    gt_retirement.masters=masters;
    ++gt_retirement.inventories;
    gt_retirement.sampling=false;
    return true;
}
