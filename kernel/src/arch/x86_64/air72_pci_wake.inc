/* Air7,2 storage pilot only. Recover one integrated controller. Do not
 * reconstruct downstream bridges or use a sibling's saved BAR. */
#include "air72_wake.h"
enum { AIR_USB_INDEX=3, AIR_USB_BAR=0xc1600004u, AIR_ROOT_COUNT=16 };

static bool air_usb_d0(const struct pci_device *p) {
    if (!(pci_read_config16(p,6)&0x10)) return false;
    uint64_t seen=0;
    for (unsigned off=pci_read_config8(p,0x34); off; ) {
        if (off<0x40 || (off&3) || (seen&(1ull<<(off/4)))) return false;
        seen|=1ull<<(off/4);
        uint32_t cap=pci_read_config32(p,off);
        if ((cap&255)==1) {
            unsigned version=(cap>>16)&7;
            return off<=0xf8 && version && version<=3 && !(pci_read_config16(p,off+4)&3);
        }
        off=(cap>>8)&255;
    }
    return false;
}

static bool air_usb_identity(const struct pci_device *p) {
    if (!p || p->bus || p->device!=20 || p->function || p->vendor_id!=0x8086 ||
        p->device_id!=0x9cb1 || p->bar[0]!=AIR_USB_BAR || p->bar[1] ||
        pci_read_config32(p,0)!=0x9cb18086 || pci_read_config32(p,8)!=0x0c033003 ||
        pci_read_config8(p,0xe) || pci_read_config32(p,0x2c)!=0x72708086 || !air_usb_d0(p))
        return false;
    for (unsigned i=2; i<6; ++i)
        if (p->bar[i] || pci_read_config32(p,0x10+4*i)) return false;
    return true;
}

/* Before selecting the saved address, verify that no other active root
 * decoder has appeared or moved. Child endpoints can only reach this
 * address through a root port window. Never touch a downstream BAR. */
static unsigned air_usb_window(const struct air_routes *s) {
    if (!s->captured || s->command[AIR_USB_INDEX]!=2 || pci_device_count()!=AIR_FUNCTIONS)
        return AIR_ROOT_IDENTITY;
    unsigned bridges=0;
    for (unsigned i=0; i<AIR_ROOT_COUNT; ++i) {
        if (i==AIR_USB_INDEX) continue;
        const struct pci_device *p=pci_device_at(i);
        if (!p || p->bus || pci_read_config32(p,0)!=((uint32_t)p->device_id<<16|p->vendor_id) ||
            pci_read_config8(p,0xe)!=p->header_type) return AIR_ROOT_IDENTITY;
        bool bridge=p->class_code==6 && p->subclass==4;
        if ((p->header_type&127)!=(unsigned)bridge) return AIR_ROOT_IDENTITY;
        unsigned b=bridges;
        if (bridge && ++bridges>5) return AIR_ROOT_IDENTITY;
        uint16_t command=pci_read_config16(p,4);
        if (command==UINT16_MAX) return AIR_ROOT_IDENTITY;
        if (!(command&2)) continue;
        unsigned conflict=bridge ? AIR_ROOT_BRIDGE : AIR_ROOT_ENDPOINT;
        if (!(s->command[i]&2)) return conflict;
        for (unsigned j=0;j<(bridge?2u:6u);j++)
            if (pci_read_config32(p,0x10+4*j)!=p->bar[j]) return conflict;
        if (bridge)
            for (unsigned j=2;j<=5;j++)
                if (pci_read_config32(p,0x18+4*j)!=s->window[b][j]) return conflict;
    }
    return bridges==5 ? 0 : AIR_ROOT_IDENTITY;
}

static uint64_t air_usb_bar(const struct pci_device *p) {
    uint32_t low=pci_read_config32(p,0x10);
    return ((uint64_t)pci_read_config32(p,0x14)<<32)|low;
}

static bool air_usb_selected(const struct pci_device *p, uint16_t command, uint64_t bar) {
    return air_usb_identity(p) && pci_read_config16(p,4)==command && air_usb_bar(p)==bar;
}

/* The saved low word and the zero upper word are the only targets.
 * Never read MMIO through an inherited mapping. The 64-bit BAR cannot
 * be updated atomically. Check both halves and the fence after each
 * write, leaving the controller disabled on a partial assignment. */
static bool air_usb_assign(const struct pci_device *p, uint16_t command, uint64_t bar) {
    if ((command&7) || !air_usb_selected(p,command,bar)) return false;
    if (bar>>32) {
        pci_write_config32(p,0x14,0);
        bar=(uint32_t)bar;
        if (!air_usb_selected(p,command,bar)) return false;
    }
    if (bar!=AIR_USB_BAR) {
        pci_write_config32(p,0x10,AIR_USB_BAR);
        if (!air_usb_selected(p,command,AIR_USB_BAR)) return false;
    }
    return true;
}

static unsigned air_wake_pci(struct air_routes *s) {
    const struct pci_device *p=pci_device_at(AIR_USB_INDEX);
    if (!air_usb_identity(p)) return AIR_USB_IDENTITY;
    uint16_t command=pci_read_config16(p,4);
    if (command & ~0x406u) return AIR_USB_COMMAND;
    uint64_t bar=air_usb_bar(p);
    /* Reference Air: 64 KiB, 64-bit non-prefetchable memory BAR,
     * 39 physical address bits. Never size a live BAR. */
    if ((bar&0xffff)!=4 || bar>>39) return AIR_USB_ADDRESS;
    unsigned conflict=air_usb_window(s);
    if (conflict) return conflict;
    if (!air_usb_selected(p,command,bar)) return AIR_USB_FENCE;

    /* Keep INTx disable. Withdraw bus mastering and, before moving
     * either half, memory decode. Never grant DMA again on this path.
     * Revocation does not drain writes. Buffers stay pinned to reset. */
    bool relocate=bar!=AIR_USB_BAR;
    uint16_t fenced=command & ~(relocate ? 6u : 4u);
    if (command!=fenced) {
        pci_write_config16(p,4,fenced);
        if (!air_usb_selected(p,fenced,bar)) return AIR_USB_FENCE;
    }
    if (relocate) {
        if (!air_usb_assign(p,fenced,bar)) return AIR_USB_ASSIGN;
        conflict=air_usb_window(s);
        if (conflict) return conflict;
        if (!air_usb_selected(p,fenced,AIR_USB_BAR)) return AIR_USB_FENCE;
    }

    if (!(fenced&2)) pci_write_config16(p,4,fenced|2);
    if (!air_usb_selected(p,fenced|2,AIR_USB_BAR)) return AIR_USB_DECODE;
    unsigned result=air_usb_window(s);
    if (!result) {
        bool layout=false;
        if (!xhci_air72_wake_halted(p,&layout)) result=layout ? AIR_USB_HALT : AIR_USB_LAYOUT;
        else if (!air_usb_selected(p,fenced|2,AIR_USB_BAR)) return AIR_USB_FENCE;
        else if (air_routes_check(s,false)) result=AIR_PCI_SAME;
        else if (s->command_only) result=AIR_PCI_COMMANDS;
        else result=s->downstream ? AIR_PCI_CHILD : AIR_PCI_ROOT;
    }
    /* Withdraw temporary decode, including after a relocation. Never
     * replay a command over changed firmware state. */
    if (!air_usb_selected(p,fenced|2,AIR_USB_BAR)) return AIR_USB_FENCE;
    if (!(fenced&2)) {
        pci_write_config16(p,4,fenced);
        if (!air_usb_selected(p,fenced,AIR_USB_BAR)) return AIR_USB_DECODE;
    }
    return result;
}
