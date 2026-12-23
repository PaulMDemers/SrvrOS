/* Consumer of the root restoration, never a second enumerator. The
 * foreground still owns the frozen compositor. No STA call or HDA
 * stream has started and the workspace has its new generation. */
static struct air_routes air_home_routes;

static bool air_home_command(unsigned i,uint16_t target) {
    const struct pci_device *p=pci_device_at(i);
    uint16_t live=pci_read_config16(p,4);
    if ((live&~0x407u) || (live&7&~air_home_routes.command[i])) return false;
    if (live!=target) pci_write_config16(p,4,target);
    return pci_read_config16(p,4)==target;
}

static bool air_wlan_recover(const struct air_routes *s) {
    unsigned parent=0;
    for (unsigned i=0;i<AIR_ROOT_BRIDGES;i++) {
        if ((s->window[i][0]&AIR_BUS_MASK)!=0x30300) continue;
        uint32_t memory=s->window[i][2];
        if (parent || (memory&0xfff0)>0xc100 || (memory>>16&0xfff0)<0xc120) return false;
        parent=AIR_FIRST_BRIDGE+i;
    }
    const struct pci_device *p=pci_device_at(17);
    if (parent!=10 || (s->command[parent]&6)!=6 || s->command[17]!=0x402 ||
        !p || p->bus!=3 || p->device || p->function || p->bar[0]!=0xc1200004 ||
        p->bar[2]!=0xc1000004 || p->bar[1] || p->bar[3] || p->bar[4] || p->bar[5] ||
        pci_read_config32(p,0)!=0x43a014e4 || pci_read_config32(p,8)!=0x02800003 ||
        pci_read_config32(p,0x2c)!=0x0117106b || pci_read_config8(p,14) ||
        !air_usb_d0(p) || !air_peer_cap(p)) return false;
    /* Config cycles work without enabling memory forwarding. Fence
     * before touching even the low halves of the two 64-bit BARs. */
    uint16_t command=pci_read_config16(p,4);
    if (command&~0x406u) return false;
    pci_write_config16(p,4,0x400);
    struct air_peer_hold hold={0};
    hold.express[1]=air_peer_cap(p);
    if (!hold.express[1] || !air_peer_idle(&hold,1,p,0x400,true)) return false;
    for (unsigned k=0;k<6;k++) {
        uint32_t value=pci_read_config32(p,16+4*k);
        if (value!=p->bar[k] && (p->bar[k]==0 || value!=4)) return false;
    }
    for (unsigned k=0;k<=2;k+=2) {
        if (pci_read_config16(p,4)!=0x400) return false;
        if (pci_read_config32(p,16+4*k)!=p->bar[k]) pci_write_config32(p,16+4*k,p->bar[k]);
    }
    return air_peer_match(&hold,1,false)==p && air_peer_idle(&hold,1,p,0x400,false) &&
        air_home_command(parent,s->command[parent]) && air_home_command(17,0x402) &&
        air_peer_idle(&hold,1,p,0x402,false);
}

/* The first wake restores the root windows and WLAN. Other downstream
 * functions can lose their BARs or disappear behind an unconfigured
 * bridge. Compare against the saved routes without restoring DMA or
 * treating an inaccessible function as an idle device. */
struct air_route_delta {
    uint32_t missing,bars,windows,commands;
};

static struct air_route_delta air_compare_routes(const struct air_routes *s) {
    struct air_route_delta delta={0};
    unsigned bridge=0;
    for (unsigned i=0;i<AIR_FUNCTIONS;i++) {
        const struct pci_device *p=pci_device_at(i);
        uint32_t bit=1u<<i;
        bool bridged=p && p->class_code==6 && p->subclass==4;
        unsigned window=bridge;
        if (bridged) ++bridge;
        if (!p || pci_read_config32(p,0)!=((uint32_t)p->device_id<<16|p->vendor_id) ||
            pci_read_config8(p,14)!=p->header_type) {
            delta.missing|=bit;
            continue;
        }
        uint16_t command=pci_read_config16(p,4);
        if (command!=s->command[i])delta.commands|=bit;
        for (unsigned k=0;k<(bridged?2u:6u);k++)
            if (pci_read_config32(p,16+4*k)!=p->bar[k])delta.bars|=bit;
        if (bridged)for (unsigned k=0;k<7;k++) {
            uint32_t word=k==1?pci_read_config16(p,0x1c):pci_read_config32(p,0x18+4*k);
            if (window>=AIR_BRIDGES || word!=s->window[window][k])delta.windows|=bit;
        }
        if (command==UINT16_MAX || pci_read_config16(p,4)!=command)delta.missing|=bit;
    }
    return delta;
}

static void air_report_routes(const struct air_routes *s) {
    struct air_route_delta delta=air_compare_routes(s);
    console_printf("air72-resume-pci: missing=%x bars=%x windows=%x commands=%x\n",
        (uint64_t)delta.missing,(uint64_t)delta.bars,(uint64_t)delta.windows,(uint64_t)delta.commands);
    for (unsigned i=0;i<AIR_FUNCTIONS;i++) {
        uint32_t bit=1u<<i;
        if ((delta.missing&bit) || !((delta.commands|delta.bars|delta.windows)&bit)) continue;
        const struct pci_device *p=pci_device_at(i);
        if (!p || pci_read_config32(p,0)!=((uint32_t)p->device_id<<16|p->vendor_id)) continue;
        console_printf("air72-resume-device: index=%u held=%x live=%x\n",
            (uint64_t)i,(uint64_t)s->command[i],(uint64_t)pci_read_config16(p,4));
    }
}

bool s3_air72_home_devices(void) {
    const struct air_routes *s=&air_home_routes;
    if (!air_online || !s->captured || !scheduler_home_held() || !console_framebuffer_muted() ||
        !air_dma_ready() || !workspace_active()) return false;
    const struct pci_device *controller=pci_device_at(AIR_USB_INDEX);
    if (!controller || !air_usb_identity(controller)) return false;
    uint16_t usb=pci_read_config16(controller,4);
    if ((usb&~0x400u)!=6 || !air_usb_recheck(s,usb)) return false;
    const struct pci_device *audio=pci_device_at(7), *gpu=pci_device_at(1);
    bool wireless=air_wlan_recover(s);
    bool hda=s->command[7]==0x402 && pci_read_config32(audio,0x2c)==0x72708086 &&
        air_home_command(7,0x402);
    /* Restore only memory decode. Display verifies the dark engine
     * and its translations before requesting the original command. */
    bool display=s->command[1]==7 && gpu->bar[0]==0xc0000004 && !gpu->bar[1] &&
        (gpu->bar[2]&~15u)==0xb0000000 && !gpu->bar[3] && air_home_command(1,2);
    bool stable=air_dma_ready() && air_usb_recheck(s,usb);
    console_printf("air72-devices: routes=%u graphics=%u wlan=%u hda=%u\n",
        (uint64_t)stable,(uint64_t)display,(uint64_t)wireless,(uint64_t)hda);
    if (stable && display && wireless && hda)air_report_routes(s);
    air_home_routes.captured=false;
    return stable && display && wireless && hda;
}
