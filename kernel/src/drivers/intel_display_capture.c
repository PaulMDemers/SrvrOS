#include "pro121_display.h"
#include <srvros/intel_display_capture.h>
#ifdef SRVROS_PRO121_AUTO
#include "pro121_scanline.inc"
#endif

/* Linux 028ef9c96e96 display register definitions, Broadwell only. All offsets
 * are in the first 2MiB MMIO block; no GGTT, status W1C, AUX or forcewake reads. */
const uint32_t intel_capture_pages[INTEL_CAPTURE_PAGES] = {
    0x45000, 0x60000, 0x61000, 0x62000, 0x6f000,
    0x70000, 0x71000, 0x72000, 0x7f000
};
/* Scanline, frame count, primary control/stride/surface/offset/live surface,
 * cursor control/base. Raw observations do not grant buffer ownership. */
const uint32_t intel_capture_pipe_offsets[INTEL_CAPTURE_PIPE_WORDS] = {
    0x000, 0x040, 0x180, 0x188, 0x19c, 0x1a4, 0x1ac, 0x080, 0x084
};
/* Horizontal/vertical total, vertical blank, DDI function, transcoder config. */
const uint32_t intel_capture_trans_offsets[INTEL_CAPTURE_TRANS_WORDS] = {
    0x000, 0x00c, 0x010, 0x400, 0x10008
};
static const uint32_t trans_base[INTEL_CAPTURE_TRANS] = {0x60000,0x61000,0x62000,0x6f000};

bool intel_capture_offset_allowed(uint32_t off) {
    for(unsigned i=0;i<4;i++) if(off==0x45400+4*i) return true;
    for(unsigned i=0;i<INTEL_CAPTURE_PIPES;i++) if(off==0x6001c+0x1000*i) return true;
    for(unsigned i=0;i<INTEL_CAPTURE_PIPES;i++)
        for(unsigned j=0;j<INTEL_CAPTURE_PIPE_WORDS;j++)
            if(off==0x70000+0x1000*i+intel_capture_pipe_offsets[j]) return true;
    for(unsigned i=0;i<INTEL_CAPTURE_TRANS;i++)
        for(unsigned j=0;j<INTEL_CAPTURE_TRANS_WORDS;j++)
            if(off==trans_base[i]+intel_capture_trans_offsets[j]) return true;
    return false;
}
#ifdef SRVROS_AIR71_HOME
#include <srvros/intel_gt_boot.h>
/* Home and its display observer must accept exactly the same command.
 * This selects the scanout checks, without bypassing hardware admission. */
static enum intel_air71_recipe observation_recipe(const char *line) {
    return intel_gt_boot_gt_bootstrap_recipe(line) ? AIR71_EFI_SCANOUT : AIR71_NONE;
}
#else
/* Match complete commands. The attended desktop has a separate capture object. */
static bool match_recipe(const char *line,const char *recipe) {
    if(!line) return false;
    for(unsigned i=0;recipe[i] || line[i];i++) {
        char c=line[i];
        if(recipe[i]=='#') {
            if(!((c>='0' && c<='9') || (c>='a' && c<='f'))) return false;
        } else if(c!=recipe[i]) return false;
    }
    return true;
}
static enum intel_air71_recipe observation_recipe(const char *line) {
#define DISPLAY_PREFIX "srvros.storage=ram srvros.workspace-volume=######## " \
    "srvros.desktop-release=################ srvros.capture=intel-display "
#define BACKING_PREFIX DISPLAY_PREFIX "srvros.intel-backing=read-only "
    if(match_recipe(line,BACKING_PREFIX "srvros.intel-cache=read-only srvros.intel-window=read-only "
                    "srvros.intel-handoff=qualify srvros.intel-gt-preflight=read-only "
                    "srvros.intel-firmware=read-only srvros.intel-wake=disabled "
                    "srvros.intel-engines=read-only srvros.intel-completion=read-only "
                    "srvros.capture-failure=reboot srvros.intel-ring=gt-bootstrap-handoff-v1"))return AIR71_EFI;
    if(match_recipe(line,BACKING_PREFIX "srvros.intel-cache=read-only srvros.intel-window=read-only "
                    "srvros.intel-handoff=qualify srvros.intel-gt-preflight=read-only "
                    "srvros.intel-firmware=read-only srvros.intel-wake=trial "
                    "srvros.intel-engines=read-only srvros.intel-completion=read-only "
                    "srvros.capture-failure=reboot srvros.intel-ring=gt-bootstrap-wake-check-v1"))return AIR71_EFI_WAKE;
    if(match_recipe(line,BACKING_PREFIX "srvros.intel-cache=read-only srvros.intel-window=read-only "
                    "srvros.intel-handoff=qualify srvros.intel-gt-preflight=read-only "
                    "srvros.intel-firmware=read-only srvros.intel-wake=trial "
                    "srvros.intel-engines=read-only srvros.intel-completion=read-only "
                    "srvros.capture-failure=reboot srvros.intel-ring=gt-bootstrap-wake-check-vcs1-wpulse-v1"))return AIR71_EFI_WAKE;
    if(match_recipe(line,BACKING_PREFIX "srvros.intel-cache=read-only srvros.intel-window=read-only "
                    "srvros.intel-handoff=qualify srvros.intel-gt-preflight=read-only "
                    "srvros.intel-firmware=read-only srvros.intel-wake=trial "
                    "srvros.intel-engines=read-only srvros.intel-completion=read-only "
                    "srvros.capture-failure=reboot srvros.intel-ring=gt-bootstrap-wake-check-vcs1-hreset-v1"))return AIR71_EFI_WAKE;
    if(match_recipe(line,BACKING_PREFIX "srvros.intel-cache=read-only srvros.intel-window=read-only "
                    "srvros.intel-handoff=qualify srvros.intel-gt-preflight=read-only "
                    "srvros.intel-firmware=read-only srvros.intel-wake=trial "
                    "srvros.intel-engines=read-only srvros.intel-completion=read-only "
                    "srvros.capture-failure=reboot srvros.intel-ring=gt-bootstrap-wake-check-vcs1-hwake-v1"))return AIR71_EFI_WAKE;
    if(match_recipe(line,BACKING_PREFIX "srvros.intel-cache=read-only srvros.intel-window=read-only "
                    "srvros.intel-handoff=qualify srvros.intel-gt-preflight=read-only "
                    "srvros.intel-firmware=read-only srvros.intel-wake=trial "
                    "srvros.intel-engines=read-only srvros.intel-completion=read-only "
                    "srvros.capture-failure=reboot srvros.intel-ring=gt-bootstrap-wake-check-vcs1-widget-v1"))return AIR71_EFI_WAKE;
    if(match_recipe(line,BACKING_PREFIX "srvros.intel-cache=read-only srvros.intel-window=read-only "
                    "srvros.intel-handoff=qualify srvros.intel-gt-preflight=read-only "
                    "srvros.intel-firmware=read-only srvros.intel-wake=trial "
                    "srvros.intel-engines=read-only srvros.intel-completion=read-only "
                    "srvros.capture-failure=reboot srvros.intel-ring=gt-bootstrap-wake-check-vcs1-vendor-v1"))return AIR71_EFI_WAKE;
    if(match_recipe(line,BACKING_PREFIX "srvros.intel-cache=read-only srvros.intel-window=read-only "
                    "srvros.intel-handoff=qualify srvros.intel-gt-preflight=read-only "
                    "srvros.intel-firmware=read-only srvros.intel-wake=trial "
                    "srvros.intel-engines=read-only srvros.intel-completion=read-only "
                    "srvros.capture-failure=reboot srvros.intel-ring=gt-bootstrap-wake-check-vcs1-transfer-v1"))return AIR71_EFI_WAKE;
    if(match_recipe(line,BACKING_PREFIX "srvros.intel-cache=read-only srvros.intel-window=read-only "
                    "srvros.intel-handoff=qualify srvros.intel-gt-preflight=read-only "
                    "srvros.intel-firmware=read-only srvros.intel-wake=trial "
                    "srvros.intel-engines=read-only srvros.intel-completion=read-only "
                    "srvros.capture-failure=reboot srvros.intel-ring=gt-bootstrap-wake-check-vcs1-d3idle-v1"))return AIR71_EFI_WAKE;
    if(match_recipe(line,BACKING_PREFIX "srvros.intel-cache=read-only srvros.intel-window=read-only "
                    "srvros.intel-handoff=qualify srvros.intel-gt-preflight=read-only "
                    "srvros.intel-firmware=read-only srvros.intel-wake=trial "
                    "srvros.intel-engines=read-only srvros.intel-completion=read-only "
                    "srvros.capture-failure=reboot srvros.intel-ring=gt-bootstrap-wake-check-vcs1-d3hot-v1"))return AIR71_EFI_WAKE;
    if(match_recipe(line,BACKING_PREFIX "srvros.intel-cache=read-only srvros.intel-window=read-only "
                    "srvros.intel-handoff=qualify srvros.intel-gt-preflight=read-only "
                    "srvros.intel-firmware=read-only srvros.intel-wake=trial "
                    "srvros.intel-engines=read-only srvros.intel-completion=read-only "
                    "srvros.capture-failure=reboot srvros.intel-ring=gt-bootstrap-wake-check-vcs1-preack-v1"))return AIR71_EFI_WAKE;
    if(match_recipe(line,BACKING_PREFIX "srvros.intel-cache=read-only srvros.intel-window=read-only "
                    "srvros.intel-handoff=qualify srvros.intel-gt-preflight=read-only "
                    "srvros.intel-firmware=read-only srvros.intel-wake=trial "
                    "srvros.intel-engines=read-only srvros.intel-completion=read-only "
                    "srvros.capture-failure=reboot srvros.intel-ring=gt-bootstrap-wake-check-vcs1-crst-v1"))return AIR71_EFI_WAKE;
    if(match_recipe(line,BACKING_PREFIX "srvros.intel-cache=read-only srvros.intel-window=read-only "
                    "srvros.intel-handoff=qualify srvros.intel-gt-preflight=read-only "
                    "srvros.intel-firmware=read-only srvros.intel-wake=trial "
                    "srvros.intel-engines=read-only srvros.intel-completion=read-only "
                    "srvros.capture-failure=reboot srvros.intel-ring=gt-bootstrap-wake-check-vcs1-restart-v1"))return AIR71_EFI_WAKE;
    if(match_recipe(line,BACKING_PREFIX "srvros.intel-cache=read-only srvros.intel-window=read-only "
                    "srvros.intel-handoff=qualify srvros.intel-gt-preflight=read-only "
                    "srvros.intel-firmware=read-only srvros.intel-wake=trial "
                    "srvros.intel-engines=read-only srvros.intel-completion=read-only "
                    "srvros.capture-failure=reboot srvros.intel-ring=gt-bootstrap-wake-check-vcs1-routes-v1"))return AIR71_EFI_WAKE;
    if(match_recipe(line,BACKING_PREFIX "srvros.intel-cache=read-only srvros.intel-window=read-only "
                    "srvros.intel-handoff=qualify srvros.intel-gt-preflight=read-only "
                    "srvros.intel-firmware=read-only srvros.intel-wake=trial "
                    "srvros.intel-engines=read-only srvros.intel-completion=read-only "
                    "srvros.capture-failure=reboot srvros.intel-ring=gt-bootstrap-wake-check-vcs1-codec-v1"))return AIR71_EFI_WAKE;
    if(match_recipe(line,BACKING_PREFIX "srvros.intel-cache=read-only srvros.intel-window=read-only "
                    "srvros.intel-handoff=qualify srvros.intel-gt-preflight=read-only "
                    "srvros.intel-firmware=read-only srvros.intel-wake=trial "
                    "srvros.intel-engines=read-only srvros.intel-completion=read-only "
                    "srvros.capture-failure=reboot srvros.intel-ring=gt-bootstrap-wake-check-vcs1-bcs-v1"))return AIR71_EFI_WAKE;
    if(match_recipe(line,BACKING_PREFIX "srvros.intel-cache=read-only srvros.intel-window=read-only "
                    "srvros.intel-handoff=qualify srvros.intel-gt-preflight=read-only "
                    "srvros.intel-firmware=read-only srvros.intel-wake=trial "
                    "srvros.intel-engines=read-only srvros.intel-completion=read-only "
                    "srvros.capture-failure=reboot srvros.intel-ring=gt-bootstrap-wake-check-vcs1-pch-v1"))return AIR71_EFI_WAKE;
    if(match_recipe(line,BACKING_PREFIX "srvros.intel-cache=read-only srvros.intel-window=read-only "
                    "srvros.intel-handoff=qualify srvros.intel-gt-preflight=read-only "
                    "srvros.intel-firmware=read-only srvros.intel-wake=trial "
                    "srvros.intel-engines=read-only srvros.intel-completion=read-only "
                    "srvros.capture-failure=reboot srvros.intel-ring=gt-bootstrap-wake-check-vcs1-c7s-v1"))return AIR71_EFI_WAKE;
    if(match_recipe(line,BACKING_PREFIX "srvros.intel-cache=read-only srvros.intel-window=read-only "
                    "srvros.intel-handoff=qualify srvros.intel-gt-preflight=read-only "
                    "srvros.intel-firmware=read-only srvros.intel-wake=trial "
                    "srvros.intel-engines=read-only srvros.intel-completion=read-only "
                    "srvros.capture-failure=reboot srvros.intel-ring=gt-bootstrap-wake-check-vcs1-depth-v1"))return AIR71_EFI_WAKE;
    if(match_recipe(line,BACKING_PREFIX "srvros.intel-cache=read-only srvros.intel-window=read-only "
                    "srvros.intel-handoff=qualify srvros.intel-gt-preflight=read-only "
                    "srvros.intel-firmware=read-only srvros.intel-wake=trial "
                    "srvros.intel-engines=read-only srvros.intel-completion=read-only "
                    "srvros.capture-failure=reboot srvros.intel-ring=gt-bootstrap-wake-check-vcs1-rtc-v1"))return AIR71_EFI_WAKE;
    if(match_recipe(line,BACKING_PREFIX "srvros.intel-cache=read-only srvros.intel-window=read-only "
                    "srvros.intel-handoff=qualify srvros.intel-gt-preflight=read-only "
                    "srvros.intel-firmware=read-only srvros.intel-wake=trial "
                    "srvros.intel-engines=read-only srvros.intel-completion=read-only "
                    "srvros.capture-failure=reboot srvros.intel-ring=gt-bootstrap-wake-check-rc6-idle-v1"))return AIR71_EFI_WAKE;
    if(match_recipe(line,BACKING_PREFIX "srvros.intel-cache=read-only srvros.intel-window=read-only "
                    "srvros.intel-handoff=qualify srvros.intel-gt-preflight=read-only "
                    "srvros.intel-firmware=read-only srvros.intel-wake=trial "
                    "srvros.intel-engines=read-only srvros.intel-completion=read-only "
                    "srvros.capture-failure=reboot srvros.intel-ring=gt-bootstrap-wake-check-vcs1-c3-v1"))return AIR71_EFI_WAKE;
    if(match_recipe(line,BACKING_PREFIX "srvros.intel-cache=read-only srvros.intel-window=read-only "
                    "srvros.intel-handoff=qualify srvros.intel-gt-preflight=read-only "
                    "srvros.intel-firmware=read-only srvros.intel-wake=trial "
                    "srvros.intel-engines=read-only srvros.intel-completion=read-only "
                    "srvros.capture-failure=reboot srvros.intel-ring=gt-bootstrap-wake-check-vcs1-v1"))return AIR71_EFI_WAKE;
    if(match_recipe(line,BACKING_PREFIX "srvros.intel-cache=read-only srvros.intel-window=read-only "
                    "srvros.intel-handoff=qualify srvros.intel-gt-preflight=read-only "
                    "srvros.intel-firmware=read-only srvros.intel-wake=trial "
                    "srvros.intel-engines=read-only srvros.intel-completion=read-only "
                    "srvros.capture-failure=reboot srvros.intel-ring=gt-bootstrap-ring-check-v1"))return AIR71_EFI_RING;
    if(match_recipe(line,BACKING_PREFIX "srvros.intel-cache=read-only srvros.intel-window=read-only "
                    "srvros.intel-handoff=qualify srvros.intel-gt-preflight=read-only "
                    "srvros.intel-firmware=read-only srvros.intel-wake=trial "
                    "srvros.intel-engines=read-only srvros.intel-completion=read-only "
                    "srvros.capture-failure=reboot srvros.intel-ring="
#ifdef SRVROS_AIR71_DESKTOP_TRIAL
                    "gt-desktop-v3 srvros.trackpad=gestures"
#else
                    "gt-bootstrap-scanout-v3"
#endif
                    ))return AIR71_EFI_SCANOUT;
    if(match_recipe(line,DISPLAY_PREFIX "srvros.intel-hpd=read-only srvros.capture-failure=reboot"))return AIR71_HPD;
    if(match_recipe(line,DISPLAY_PREFIX "srvros.capture-failure=reboot"))return AIR71_DISPLAY;
    if(match_recipe(line,BACKING_PREFIX "srvros.capture-failure=reboot"))return AIR71_BACKING;
    if(match_recipe(line,BACKING_PREFIX "srvros.intel-lifetime=shadow srvros.capture-failure=reboot"))return AIR71_SHADOW;
    if(match_recipe(line,BACKING_PREFIX "srvros.intel-dma=read-only srvros.capture-failure=reboot"))return AIR71_DMA;
    if(match_recipe(line,BACKING_PREFIX "srvros.intel-cache=read-only srvros.intel-window=read-only "
                    "srvros.capture-failure=reboot"))return AIR71_WINDOW;
    if(match_recipe(line,BACKING_PREFIX "srvros.intel-cache=read-only srvros.intel-window=read-only "
                    "srvros.intel-handoff=qualify srvros.capture-failure=reboot"))return AIR71_HANDOFF;
    if(match_recipe(line,BACKING_PREFIX "srvros.intel-cache=read-only srvros.intel-window=read-only "
                    "srvros.intel-handoff=qualify srvros.intel-gt-preflight=read-only "
                    "srvros.capture-failure=reboot"))return AIR71_GT_PREFLIGHT;
    if(match_recipe(line,BACKING_PREFIX "srvros.intel-cache=read-only srvros.intel-window=read-only "
                    "srvros.intel-handoff=qualify srvros.intel-gt-preflight=read-only "
                    "srvros.intel-firmware=read-only srvros.capture-failure=reboot"))return AIR71_FIRMWARE;
    if(match_recipe(line,BACKING_PREFIX "srvros.intel-cache=read-only srvros.intel-window=read-only "
                    "srvros.intel-handoff=qualify srvros.intel-gt-preflight=read-only "
                    "srvros.intel-firmware=read-only srvros.intel-hda=read-only "
                    "srvros.capture-failure=reboot"))return AIR71_HDA;
    if(match_recipe(line,BACKING_PREFIX "srvros.intel-cache=read-only srvros.intel-window=read-only "
                    "srvros.intel-handoff=qualify srvros.intel-gt-preflight=read-only "
                    "srvros.intel-firmware=read-only srvros.intel-hda=owner-trial "
                    "srvros.intel-hda-policy=cooperative-efi-v1 srvros.capture-failure=reboot"))return AIR71_HDA_OWNER;
    if(match_recipe(line,BACKING_PREFIX "srvros.intel-cache=read-only srvros.intel-window=read-only "
                    "srvros.intel-handoff=qualify srvros.intel-gt-preflight=read-only "
                    "srvros.intel-firmware=read-only srvros.intel-hda=lease-trial "
                    "srvros.intel-hda-policy=cooperative-efi-v1 srvros.capture-failure=reboot"))return AIR71_HDA_LEASE;
    if(match_recipe(line,BACKING_PREFIX "srvros.intel-cache=read-only srvros.intel-window=read-only "
                    "srvros.intel-handoff=qualify srvros.intel-gt-preflight=read-only "
                    "srvros.intel-firmware=read-only srvros.intel-hda=lease-trial "
                    "srvros.intel-hda-policy=cooperative-efi-v1 srvros.intel-readers=read-only "
                    "srvros.capture-failure=reboot"))return AIR71_READERS;
    if(match_recipe(line,BACKING_PREFIX "srvros.intel-cache=read-only srvros.intel-window=read-only "
                    "srvros.intel-handoff=qualify srvros.intel-gt-preflight=read-only "
                    "srvros.intel-firmware=read-only srvros.intel-wake=trial "
                    "srvros.capture-failure=reboot"))return AIR71_WAKE;
    if(match_recipe(line,BACKING_PREFIX "srvros.intel-cache=read-only srvros.intel-window=read-only "
                    "srvros.intel-handoff=qualify srvros.intel-gt-preflight=read-only "
                    "srvros.intel-firmware=read-only srvros.intel-wake=trial "
                    "srvros.intel-engines=read-only srvros.capture-failure=reboot"))return AIR71_ENGINES;
    if(match_recipe(line,BACKING_PREFIX "srvros.intel-cache=read-only srvros.intel-window=read-only "
                    "srvros.intel-handoff=qualify srvros.intel-gt-preflight=read-only "
                    "srvros.intel-firmware=read-only srvros.intel-wake=trial "
                    "srvros.intel-engines=read-only srvros.intel-blitter=retire "
                    "srvros.capture-failure=reboot"))return AIR71_BLITTER;
    if(match_recipe(line,BACKING_PREFIX "srvros.intel-cache=read-only srvros.intel-window=read-only "
                    "srvros.intel-handoff=qualify srvros.intel-gt-preflight=read-only "
                    "srvros.intel-firmware=read-only srvros.intel-wake=trial "
                    "srvros.intel-engines=read-only srvros.intel-shutdown=qualify srvros.intel-blitter=retire "
                    "srvros.capture-failure=reboot"))return AIR71_SHUTDOWN;
    if(match_recipe(line,BACKING_PREFIX "srvros.intel-cache=read-only srvros.intel-window=read-only "
                    "srvros.intel-handoff=qualify srvros.intel-gt-preflight=read-only "
                    "srvros.intel-firmware=read-only srvros.intel-wake=trial "
                    "srvros.intel-engines=read-only srvros.intel-completion=read-only "
                    "srvros.capture-failure=reboot"))return AIR71_COMPLETION;
    if(match_recipe(line,BACKING_PREFIX "srvros.intel-cache=read-only srvros.intel-window=read-only "
                    "srvros.intel-handoff=qualify srvros.intel-gt-preflight=read-only "
                    "srvros.intel-firmware=read-only srvros.intel-wake=trial "
                    "srvros.intel-engines=read-only srvros.intel-completion=read-only "
                    "srvros.intel-takeover=preflight srvros.capture-failure=reboot"))return AIR71_TAKEOVER;
    if(match_recipe(line,BACKING_PREFIX "srvros.intel-cache=read-only srvros.intel-window=read-only "
                    "srvros.intel-handoff=qualify srvros.intel-gt-preflight=read-only "
                    "srvros.intel-firmware=read-only srvros.intel-wake=trial "
                    "srvros.intel-engines=read-only srvros.intel-completion=read-only "
                    "srvros.intel-takeover=preflight srvros.intel-requester=read-only "
                    "srvros.capture-failure=reboot"))return AIR71_REQUESTER;
    if(match_recipe(line,BACKING_PREFIX "srvros.intel-cache=read-only srvros.intel-window=read-only "
                    "srvros.intel-handoff=qualify srvros.intel-gt-preflight=read-only "
                    "srvros.intel-firmware=read-only srvros.intel-wake=trial "
                    "srvros.intel-engines=read-only srvros.intel-completion=read-only "
                    "srvros.intel-takeover=preflight srvros.intel-engines-prepare=request-cancel "
                    "srvros.capture-failure=reboot"))return AIR71_PREPARE;
    if(match_recipe(line,BACKING_PREFIX "srvros.intel-cache=read-only srvros.intel-window=read-only "
                    "srvros.intel-handoff=qualify srvros.intel-gt-preflight=read-only "
                    "srvros.intel-firmware=read-only srvros.intel-wake=trial "
                    "srvros.intel-engines=read-only srvros.intel-completion=read-only "
                    "srvros.capture-failure=reboot srvros.intel-ring=entry-v1"))return AIR71_RING_ENTRY;
    if(match_recipe(line,BACKING_PREFIX "srvros.intel-cache=read-only srvros.intel-window=read-only "
                    "srvros.intel-handoff=qualify srvros.intel-gt-preflight=read-only "
                    "srvros.intel-firmware=read-only srvros.intel-wake=trial "
                    "srvros.intel-engines=read-only srvros.intel-completion=read-only "
                    "srvros.intel-takeover=preflight srvros.intel-held-requester=read-only "
                    "srvros.intel-bcs-reset=held-blitter-only srvros.intel-engines-prepare=request-cancel "
                    "srvros.capture-failure=reboot srvros.intel-interval=read-only srvros.intel-rehold=request-cancel srvros.intel-joint=hda-claim "
                    "srvros.intel-gpu-requester=hold"))return AIR71_GPU_HOLD;
    if(match_recipe(line,BACKING_PREFIX "srvros.intel-cache=read-only srvros.intel-window=read-only "
                    "srvros.intel-handoff=qualify srvros.intel-gt-preflight=read-only "
                    "srvros.intel-firmware=read-only srvros.intel-wake=trial "
                    "srvros.intel-engines=read-only srvros.intel-completion=read-only "
                    "srvros.intel-takeover=preflight srvros.intel-held-requester=read-only "
                    "srvros.intel-bcs-reset=held-blitter-only srvros.intel-engines-prepare=request-cancel "
                    "srvros.capture-failure=reboot srvros.intel-interval=read-only srvros.intel-rehold=request-cancel srvros.intel-joint=hda-claim"))return AIR71_JOINT;
    if(match_recipe(line,BACKING_PREFIX "srvros.intel-cache=read-only srvros.intel-window=read-only "
                    "srvros.intel-handoff=qualify srvros.intel-gt-preflight=read-only "
                    "srvros.intel-firmware=read-only srvros.intel-wake=trial "
                    "srvros.intel-engines=read-only srvros.intel-completion=read-only "
                    "srvros.intel-takeover=preflight srvros.intel-held-requester=read-only "
                    "srvros.intel-bcs-reset=held-blitter-only srvros.intel-engines-prepare=request-cancel "
                    "srvros.capture-failure=reboot srvros.intel-interval=read-only srvros.intel-rehold=request-cancel"))return AIR71_REHOLD;
    if(match_recipe(line,BACKING_PREFIX "srvros.intel-cache=read-only srvros.intel-window=read-only "
                    "srvros.intel-handoff=qualify srvros.intel-gt-preflight=read-only "
                    "srvros.intel-firmware=read-only srvros.intel-wake=trial "
                    "srvros.intel-engines=read-only srvros.intel-completion=read-only "
                    "srvros.intel-takeover=preflight srvros.intel-held-requester=read-only "
                    "srvros.intel-bcs-reset=held-blitter-only srvros.intel-engines-prepare=request-cancel "
                    "srvros.capture-failure=reboot srvros.intel-interval=read-only"))return AIR71_INTERVAL;
    if(match_recipe(line,BACKING_PREFIX "srvros.intel-cache=read-only srvros.intel-window=read-only "
                    "srvros.intel-handoff=qualify srvros.intel-gt-preflight=read-only "
                    "srvros.intel-firmware=read-only srvros.intel-wake=trial "
                    "srvros.intel-engines=read-only srvros.intel-completion=read-only "
                    "srvros.intel-takeover=preflight srvros.intel-held-requester=read-only "
                    "srvros.intel-bcs-reset=held-blitter-only srvros.intel-engines-prepare=request-cancel "
                    "srvros.capture-failure=reboot"))return AIR71_HELD_RESET;
    if(match_recipe(line,BACKING_PREFIX "srvros.intel-cache=read-only srvros.intel-window=read-only "
                    "srvros.intel-handoff=qualify srvros.intel-gt-preflight=read-only "
                    "srvros.intel-firmware=read-only srvros.intel-wake=trial "
                    "srvros.intel-engines=read-only srvros.intel-completion=read-only "
                    "srvros.intel-takeover=preflight srvros.intel-held-requester=read-only "
                    "srvros.intel-engines-prepare=request-cancel "
                    "srvros.capture-failure=reboot"))return AIR71_HELD;
    if(match_recipe(line,BACKING_PREFIX "srvros.intel-cache=read-only srvros.intel-window=read-only "
                    "srvros.intel-handoff=qualify srvros.intel-gt-preflight=read-only "
                    "srvros.intel-firmware=read-only srvros.intel-wake=trial "
                    "srvros.intel-engines=read-only srvros.intel-completion=read-only "
                    "srvros.intel-reset-ready=request-cancel srvros.capture-failure=reboot"))return AIR71_RESET_READY;
    if(match_recipe(line,BACKING_PREFIX "srvros.intel-cache=read-only srvros.intel-window=read-only "
                    "srvros.intel-handoff=qualify srvros.intel-gt-preflight=read-only "
                    "srvros.intel-firmware=read-only srvros.intel-wake=trial "
                    "srvros.intel-engines=read-only srvros.intel-completion=read-only "
                    "srvros.intel-bcs-reset=blitter-only srvros.intel-shutdown=observe-disabled"
                    " srvros.capture-failure=reboot"))return AIR71_BCS_RESET;
    return AIR71_NONE;
#undef BACKING_PREFIX
#undef DISPLAY_PREFIX
}
#endif
static enum intel_capture_status admit(const struct intel_capture_identity *id, uint64_t *base,
                                        const struct intel_capture_fb *fb,enum intel_air71_recipe kind,bool pro121) {
    if(!id->firmware_match || id->id!=(pro121?0x162b8086:0x16268086) || id->class_rev!=0x03000009 ||
       id->pch!=0x9cc38086) return INTEL_CAPTURE_IDENTITY;
    if(pro121) {
        if(id->subsystem!=0x013f106b) return INTEL_CAPTURE_IDENTITY;
    } else if(id->subsystem==0x011a106b && kind!=AIR71_NONE) {
        if(id->bar[0]!=0xc0000004 || id->bar[1] || id->bar[2]!=0xb000000c || id->bar[3])
            return INTEL_CAPTURE_ACCESS;
        if(fb->width!=1366 || fb->height!=768 || fb->pitch!=5632 || (fb->physical&4095) ||
           fb->physical<0xb0000000 || fb->physical>0xc0000000ull-5632*768)
            return INTEL_CAPTURE_FRAMEBUFFER;
    } else if(id->subsystem!=0x011b106b) return INTEL_CAPTURE_IDENTITY;
    *base=((uint64_t)id->bar[1]<<32)|(id->bar[0]&~15u);
    /* Captured BAR0 alignment; conservative fixed 2MiB display-MMIO prefix.
     * No BAR sizing writes and no interpretation of the remaining GGTT range. */
    if((id->command&2)==0 || !id->power_valid || (id->pm&3) || !id->mmio_safe ||
       (id->bar[0]&0xffffff)!=4 || !*base || *base>((1ull<<39)-0x1000000))
        return INTEL_CAPTURE_ACCESS;
    return INTEL_CAPTURE_OBSERVED;
}
static bool same(const struct intel_capture_identity *a,const struct intel_capture_identity *b) {
    if(a->id!=b->id || a->class_rev!=b->class_rev || a->subsystem!=b->subsystem ||
       a->pch!=b->pch || a->command!=b->command || a->pm!=b->pm ||
       a->power_valid!=b->power_valid || a->firmware_match!=b->firmware_match ||
       a->mmio_safe!=b->mmio_safe) return false;
    for(unsigned i=0;i<4;i++) if(a->bar[i]!=b->bar[i]) return false;
    return true;
}
static bool hpd_baseline(const struct intel_capture_result *r) {
    return r && r->status==INTEL_CAPTURE_OBSERVED && r->air71_recipe==AIR71_HPD &&
        r->mapped==INTEL_CAPTURE_PAGES && !r->retained && r->active_planes==1 &&
        r->after.subsystem==0x011a106b && same(&r->before,&r->after);
}

bool intel_hpd_capture_matches(const struct intel_capture_result *r,
                               const struct intel_capture_identity *id) {
    uint64_t base=0;
    return hpd_baseline(r) && id && same(&r->after,id) &&
        admit(id,&base,&r->fb,AIR71_HPD,false)==INTEL_CAPTURE_OBSERVED && base==r->mmio_base;
}
/* Read the PCH live level only. No pending interrupt, enable, AUX or
 * hotplug control registers are accessed. Keep raw history for debounce
 * and evidence review after the temporary mapping has retired. */
void intel_hpd_observe(struct intel_hpd_watch *w,const struct intel_capture_result *r,
                       const struct intel_capture_io *io) {
    if(!w)return;
    *w=(struct intel_hpd_watch){.status=INTEL_CAPTURE_INVALID};
    if(!hpd_baseline(r) || !io || !io->identity || !io->map || !io->read || !io->unmap || !io->now)return;
    struct intel_capture_identity id;
    w->status=INTEL_CAPTURE_IDENTITY;
    if(!io->identity(io->ctx,&id) || !intel_hpd_capture_matches(r,&id))return;
    w->status=INTEL_CAPTURE_MAP;
    if(!io->map(io->ctx,0,r->mmio_base+INTEL_HPD_SDEISR))return;
    uint64_t start=io->now(io->ctx),last=start;
    w->status=INTEL_CAPTURE_CLOCK;
    if(!start || start<r->sample[1].end_us)goto done;
    for(unsigned i=0;i<INTEL_HPD_SAMPLES;i++) {
        uint64_t at=last;
        w->status=INTEL_CAPTURE_CLOCK;
        for(unsigned spin=0;i && at-last<100000;spin++) {
            if(spin==4000000)goto done;
            uint64_t tick=io->now(io->ctx);
            if(tick<at || tick-last>150000)goto done;
            at=tick;
#if defined(__x86_64__) || defined(__i386__)
            __asm__ volatile("pause");
#endif
        }
        if(at-start>11000000)goto done;
        w->status=INTEL_CAPTURE_UNSTABLE;
        if(!io->identity(io->ctx,&id) || !same(&r->after,&id))goto done;
        uint32_t raw;
        w->status=INTEL_CAPTURE_REGISTER;
        if(!io->read(io->ctx,INTEL_HPD_SDEISR,&raw) || raw==UINT32_MAX)goto done;
        w->levels[i]=(raw>>21)&7u;
        w->elapsed_us[i]=(uint32_t)(at-start);
        w->count++;
        last=at;
    }
    w->status=io->identity(io->ctx,&id) && same(&r->after,&id) ?
        INTEL_CAPTURE_OBSERVED:INTEL_CAPTURE_UNSTABLE;
done:
    if(!io->unmap(io->ctx,0)) {
        w->retained=1;
        w->status=INTEL_CAPTURE_RETAINED_MAPPING;
    }
}

static bool fb_valid(const struct intel_capture_fb *f,uint64_t base) {
    if(!f->physical || !f->width || f->width>4096 || !f->height || f->height>4096 ||
       f->pitch<f->width*4 || f->pitch>65536 || (f->pitch&3) || f->bpp!=32 ||
       f->model!=1 || f->red_size!=8 || f->red_shift!=16 || f->green_size!=8 ||
       f->green_shift!=8 || f->blue_size!=8 || f->blue_shift!=0) return false;
    uint64_t bytes=f->pitch*f->height;
    if(f->physical>((1ull<<52)-bytes)) return false;
    /* Keep the boot framebuffer out of the entire captured BAR0 window,
     * including reserved/GGTT space that the diagnostic itself never maps. */
    return f->physical+bytes<=base || f->physical>=base+0x1000000;
}
static bool read_word(const struct intel_capture_io *io,struct intel_capture_sample *s,
                      uint32_t off,uint32_t *value) {
    if(!intel_capture_offset_allowed(off) || !io->read(io->ctx,off,value)) return false;
    s->reads++;
    return *value!=UINT32_MAX;
}
static enum intel_capture_status sample(const struct intel_capture_io *io,
                                       struct intel_capture_sample *s) {
    s->begin_us=io->now(io->ctx);
    for(unsigned i=0;i<4;i++) {
        if(!read_word(io,s,0x45400+4*i,&s->well_before[i])) return INTEL_CAPTURE_REGISTER;
        if(!(s->well_before[i]&(1u<<30))) return INTEL_CAPTURE_WELL_OFF;
    }
    for(unsigned i=0;i<INTEL_CAPTURE_PIPES;i++)
        for(unsigned j=0;j<INTEL_CAPTURE_PIPE_WORDS;j++)
            if(!read_word(io,s,0x70000+0x1000*i+intel_capture_pipe_offsets[j],&s->pipe[i][j]))
                return INTEL_CAPTURE_REGISTER;
    for(unsigned i=0;i<INTEL_CAPTURE_PIPES;i++)
        if(!read_word(io,s,0x6001c+0x1000*i,&s->source[i])) return INTEL_CAPTURE_REGISTER;
    for(unsigned i=0;i<INTEL_CAPTURE_TRANS;i++)
        for(unsigned j=0;j<INTEL_CAPTURE_TRANS_WORDS;j++)
            if(!read_word(io,s,trans_base[i]+intel_capture_trans_offsets[j],&s->trans[i][j]))
                return INTEL_CAPTURE_REGISTER;
    for(unsigned i=0;i<4;i++) {
        if(!read_word(io,s,0x45400+4*i,&s->well_after[i])) return INTEL_CAPTURE_REGISTER;
        if(s->well_after[i]!=s->well_before[i]) return INTEL_CAPTURE_UNSTABLE;
    }
    s->end_us=io->now(io->ctx);
    if(s->end_us<s->begin_us || s->end_us-s->begin_us>100000) return INTEL_CAPTURE_CLOCK;
    return INTEL_CAPTURE_OBSERVED;
}
bool intel_display_capture_boot(struct intel_capture_result *r,const struct intel_capture_fb *fb,
                                const struct intel_capture_io *io,const char *cmdline) {
    return intel_display_capture_timed(r,fb,io,cmdline,0);
}

/* Observe only pipe A. The first edge discards the initial partial refresh.
 * No changes to the plane or to the duration of a forcewake lease. */
static bool measure_air71(const struct intel_capture_io *io,struct intel_air71_timing *t) {
    uint32_t last;
    uint64_t start=io->now(io->ctx),prev=start;
    if(!start || !io->read(io->ctx,0x70040,&last))return false;
    while(t->polls<500000) {
        uint32_t frame,line,check;
        ++t->polls;
        if(!io->read(io->ctx,0x70040,&frame))return false;
        uint64_t at=io->now(io->ctx);
        if(at<prev || at-start>120000)return false;
        prev=at;
        if(frame==last)continue;
        if(frame-last!=1u || !io->read(io->ctx,0x70000,&line) || line>=800 ||
           !io->read(io->ctx,0x70040,&check) || check!=frame)return false;
        unsigned n=t->edges;
        if(n && (at-t->timestamp[n-1]<12000 || at-t->timestamp[n-1]>22000))return false;
        t->timestamp[n]=at;t->line[n]=line;t->frame[n]=frame;
        last=frame;
        if(++t->edges==INTEL_AIR71_EDGES)return true;
    }
    return false;
}
static bool capture_display(bool pro121,struct intel_capture_result *r,const struct intel_capture_fb *fb,
                                 const struct intel_capture_io *io,const char *cmdline,
                                 struct intel_air71_timing *timing) {
    if(timing)*timing=(struct intel_air71_timing){0};
    if(!r) return false;
    *r=(struct intel_capture_result){0};
    if(!fb || !io || !io->identity || !io->map || !io->unmap || !io->read || !io->now) return false;
    r->fb=*fb;
    if(!io->identity(io->ctx,&r->before)) {r->status=INTEL_CAPTURE_IDENTITY;return false;}
    enum intel_air71_recipe kind=r->before.subsystem==0x011a106b ? observation_recipe(cmdline) : AIR71_NONE;
    r->status=admit(&r->before,&r->mmio_base,fb,kind,pro121);
    if(r->status!=INTEL_CAPTURE_OBSERVED) return false;
    r->air71_recipe=kind;
    if(!fb_valid(fb,r->mmio_base)) {r->status=INTEL_CAPTURE_FRAMEBUFFER;return false;}
    if(pro121) {
        const uint32_t *bar=r->before.bar;
        if(bar[0]!=0xc0000004 || bar[1] || bar[2]!=0xb000000c || bar[3]) {
            r->status=INTEL_CAPTURE_ACCESS;
            return false;
        }
        if(fb->width!=2560 || fb->height!=1600 || fb->pitch!=10240 ||
           (fb->physical&4095) || fb->physical<0xb0000000 ||
           fb->physical>0xc0000000-fb->pitch*fb->height) {
            r->status=INTEL_CAPTURE_FRAMEBUFFER;
            return false;
        }
    }
    for(unsigned i=0;i<INTEL_CAPTURE_PAGES;i++) {
        if(!io->map(io->ctx,i,r->mmio_base+intel_capture_pages[i])) {r->status=INTEL_CAPTURE_MAP;goto done;}
        r->mapped++;
    }
    if(!io->identity(io->ctx,&r->after) || !same(&r->before,&r->after)) {
        r->status=INTEL_CAPTURE_UNSTABLE;goto done;
    }
    r->status=sample(io,&r->sample[0]);
    if(r->status!=INTEL_CAPTURE_OBSERVED) goto done;
    uint64_t start=io->now(io->ctx),previous=start;
    if(start<r->sample[0].end_us) {r->status=INTEL_CAPTURE_CLOCK;goto done;}
    bool elapsed=false;
#ifdef SRVROS_PRO121_AUTO
    if(pro121) {
        if(!scan_mode(&r->sample[0])) {r->status=INTEL_CAPTURE_UNSTABLE;goto done;}
        scan=(struct pro121_trace){.start=start,.anchor=start,.next=start};
    }
#endif
    for(unsigned spin=0;spin<1000000;spin++) {
        uint64_t now=io->now(io->ctx);
        if(now<previous || now-start>100000) {r->status=INTEL_CAPTURE_CLOCK;goto done;}
        previous=now;
        if(now-start>=20000) {elapsed=true;break;}
#ifdef SRVROS_PRO121_AUTO
        if(pro121 && !scan_step(io,now)) {r->status=INTEL_CAPTURE_UNSTABLE;goto done;}
#endif
    }
    if(!elapsed) {r->status=INTEL_CAPTURE_CLOCK;goto done;}
    if(!io->identity(io->ctx,&r->after) || !same(&r->before,&r->after)) {
        r->status=INTEL_CAPTURE_UNSTABLE;goto done;
    }
    r->status=sample(io,&r->sample[1]);
    if(r->status!=INTEL_CAPTURE_OBSERVED) goto done;
    if(r->sample[1].begin_us<previous || r->sample[1].begin_us-r->sample[0].end_us<20000 ||
       r->sample[1].begin_us-r->sample[0].end_us>100000) {r->status=INTEL_CAPTURE_CLOCK;goto done;}
    if(!io->identity(io->ctx,&r->after) || !same(&r->before,&r->after)) {
        r->status=INTEL_CAPTURE_UNSTABLE;goto done;
    }
    for(unsigned k=0;k<4;k++)
        if(r->sample[0].well_before[k]!=r->sample[1].well_before[k]) {r->status=INTEL_CAPTURE_UNSTABLE;goto done;}
    for(unsigned i=0;i<INTEL_CAPTURE_PIPES;i++) {
        if(r->sample[0].source[i]!=r->sample[1].source[i]) {r->status=INTEL_CAPTURE_UNSTABLE;goto done;}
        for(unsigned j=2;j<INTEL_CAPTURE_PIPE_WORDS;j++)
            if(r->sample[0].pipe[i][j]!=r->sample[1].pipe[i][j]) {r->status=INTEL_CAPTURE_UNSTABLE;goto done;}
        uint32_t *p=r->sample[1].pipe[i];
        if(p[2]&(1u<<31)) r->active_planes|=1u<<i;
        uint64_t aperture=((uint64_t)r->before.bar[3]<<32)|(r->before.bar[2]&~15u);
        /* A numerical relation only: aperture extent and GGTT PTE backing are
         * deliberately unproven. No backing address or PTE is dereferenced. */
        if((p[2]&(1u<<31)) && ((p[2]>>26)&15)==6 && !(p[2]&((1u<<10)|(1u<<15))) &&
           ((r->sample[1].source[i]>>16)&0x1fff)+1==fb->width &&
           (r->sample[1].source[i]&0xfff)+1==fb->height &&
           p[3]==fb->pitch && !p[5] && p[4]==p[6] && (r->before.bar[2]&15)==12 &&
           aperture && fb->physical>=aperture && fb->physical-aperture==(p[4]&~4095u))
            r->linear_relation|=1u<<i;
    }
    for(unsigned i=0;i<INTEL_CAPTURE_TRANS;i++)
        for(unsigned j=0;j<INTEL_CAPTURE_TRANS_WORDS;j++)
            if(r->sample[0].trans[i][j]!=r->sample[1].trans[i][j]) {r->status=INTEL_CAPTURE_UNSTABLE;goto done;}
    if(timing && kind==AIR71_EFI_RING) {
        const struct intel_capture_sample *s=&r->sample[1];
        if(r->active_planes!=1 || s->source[0]!=0x055502ff || s->pipe[0][2]!=0x98000400 ||
           s->pipe[0][3]!=5632 || s->trans[3][1]!=0x031f02ff || s->trans[3][2]!=0x031f02ff ||
           !measure_air71(io,timing) || !io->identity(io->ctx,&r->after) || !same(&r->before,&r->after))
            r->status=INTEL_CAPTURE_UNSTABLE;
    }
done:
    for(unsigned i=r->mapped;i>0;i--) if(!io->unmap(io->ctx,i-1)) r->retained|=1u<<(i-1);
    if(r->retained) r->status=INTEL_CAPTURE_RETAINED_MAPPING;
#ifdef SRVROS_PRO121_AUTO
    if(pro121 && r->status==INTEL_CAPTURE_OBSERVED)scan_report();
#endif
    return r->status==INTEL_CAPTURE_OBSERVED;
}
/* Decode only the already-admitted pair of snapshots. Broadwell
 * TRANS_DDI_FUNC_CTL fields follow Linux v6.12 i915_reg.h. Disabled
 * transcoders and FDI do not establish a digital connector route. */
bool intel_display_route(const struct intel_capture_result *r,unsigned trans,
                         struct intel_display_route *out) {
    if(!r || !out || trans>=INTEL_CAPTURE_TRANS || r->status!=INTEL_CAPTURE_OBSERVED ||
       r->retained || (r->before.id!=0x16268086 && r->before.id!=0x162b8086))return false;
    const uint32_t *t=r->sample[1].trans[trans];
    uint32_t ddi=t[3];
    if(!(ddi>>31) || (t[4]>>30)!=3 || t[4]==UINT32_MAX ||
       ddi!=r->sample[0].trans[trans][3] || t[4]!=r->sample[0].trans[trans][4])return false;
    unsigned port=(ddi>>28)&7,mode=(ddi>>24)&7,pipe=trans;
    static const char *const links[]={"hdmi","dvi","dp-sst","dp-mst"};
    if(mode>3 || port>4)return false;
    if(trans==3) {
        unsigned input=(ddi>>12)&7;
        if(port || mode!=2 || (input && (input<4 || input>6)))return false;
        pipe=input?input-4:0;
    } else if(!port)return false;
    uint32_t source=r->sample[1].source[pipe];
    if(source!=r->sample[0].source[pipe] || source==UINT32_MAX ||
       !(r->active_planes&(1u<<pipe)))return false;
    *out=(struct intel_display_route){port,pipe,1+((source>>16)&0x1fff),
                                     1+(source&0xfff),trans==3?"edp":links[mode]};
    return true;
}

const char *intel_capture_status_name(enum intel_capture_status s) {
    static const char *names[]={"invalid","observed","identity-refused","access-refused",
        "framebuffer-refused","map-failed","well-off","register-invalid","unstable",
        "clock-invalid","mapping-retained"};
    return (unsigned)s<sizeof(names)/sizeof(names[0])?names[s]:"invalid";
}

bool intel_display_capture(struct intel_capture_result *r,const struct intel_capture_fb *fb,
                           const struct intel_capture_io *io) {
    return intel_display_capture_boot(r,fb,io,0);
}

bool pro121_display_capture(struct intel_capture_result *r,const struct intel_capture_fb *fb,
                             const struct intel_capture_io *io) {
    return capture_display(true,r,fb,io,0,0);
}

bool intel_display_capture_timed(struct intel_capture_result *r,const struct intel_capture_fb *fb,
                                 const struct intel_capture_io *io,const char *cmdline,
                                 struct intel_air71_timing *timing) {
    return capture_display(false,r,fb,io,cmdline,timing);
}
