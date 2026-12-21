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
static bool air_usb_window(const struct air_routes *s) {
    if (!s->captured || s->command[AIR_USB_INDEX]!=2 || pci_device_count()!=AIR_FUNCTIONS)
        return false;
    unsigned bridges=0;
    for (unsigned i=0; i<AIR_ROOT_COUNT; ++i) {
        if (i==AIR_USB_INDEX) continue;
        const struct pci_device *p=pci_device_at(i);
        if (!p || p->bus || pci_read_config32(p,0)!=((uint32_t)p->device_id<<16|p->vendor_id) ||
            pci_read_config8(p,0xe)!=p->header_type) return false;
        bool bridge=p->class_code==6 && p->subclass==4;
        if ((p->header_type&127)!=(unsigned)bridge) return false;
        unsigned b=bridges;
        if (bridge && ++bridges>5) return false;
        uint16_t command=pci_read_config16(p,4);
        if (command==UINT16_MAX) return false;
        if (!(command&2)) continue;
        if (!(s->command[i]&2)) return false;
        for (unsigned j=0;j<(bridge?2u:6u);j++)
            if (pci_read_config32(p,0x10+4*j)!=p->bar[j]) return false;
        if (bridge)
            for (unsigned j=2;j<=5;j++)
                if (pci_read_config32(p,0x18+4*j)!=s->window[b][j]) return false;
    }
    return bridges==5;
}

static bool air_usb_selected(const struct pci_device *p, uint16_t command, uint32_t bar) {
    return air_usb_identity(p) && pci_read_config16(p,4)==command &&
        pci_read_config32(p,0x10)==bar && !pci_read_config32(p,0x14);
}

static unsigned air_wake_pci(struct air_routes *s) {
    const struct pci_device *p=pci_device_at(AIR_USB_INDEX);
    if (!air_usb_identity(p)) return AIR_USB_IDENTITY;
    uint16_t command=pci_read_config16(p,4);
    /* Accept only memory decode, bus master and INTx disable. */
    if (command & ~0x406u) return AIR_USB_COMMAND;
    uint32_t bar=pci_read_config32(p,0x10);
    /* The 64-bit memory type is hardwired. Never move an assigned BAR
     * or program it with decode live. Do not probe its size. */
    if ((bar!=AIR_USB_BAR && (bar!=4 || (command&2))) || pci_read_config32(p,0x14))
        return AIR_USB_ADDRESS;
    if (!air_usb_window(s)) return AIR_USB_DECODE;
    if (!air_usb_selected(p,command,bar)) return AIR_USB_FENCE;

    /* Firmware may have re-enabled bus mastering since the pre-sleep
     * halt. Revoke it with a halfword write before BAR writes or MMIO.
     * This does not drain posted writes. Keep all DMA buffers pinned
     * until reset and never replay the incoming master bit. */
    bool revoked=(command&4)!=0;
    if (revoked) {
        command &= ~4u;
        pci_write_config16(p,4,command);
        if (!air_usb_selected(p,command,bar)) return AIR_USB_FENCE;
    }
    if (bar==4) {
        pci_write_config32(p,0x10,AIR_USB_BAR);
        if (!air_usb_selected(p,command,AIR_USB_BAR)) return AIR_USB_ADDRESS;
    }
    if (!(command&2)) pci_write_config16(p,4,command|2);
    if (!air_usb_selected(p,command|2,AIR_USB_BAR)) return AIR_USB_DECODE;
    unsigned result=AIR_USB_DECODE;
    if (air_usb_window(s)) {
        bool layout=false;
        if (!xhci_air72_wake_halted(p,&layout)) result=layout ? AIR_USB_HALT : AIR_USB_LAYOUT;
        else if (air_usb_selected(p,command|2,AIR_USB_BAR)) {
            if (air_routes_check(s,false)) result=AIR_PCI_SAME;
            else if (s->command_only) result=AIR_PCI_COMMANDS;
            else result=s->downstream ? AIR_PCI_CHILD : AIR_PCI_ROOT;
            if (revoked) result+=AIR_PCI_REVOKED_OFFSET;
        }
    }
    /* Temporary decode only. Leave an assigned BAR fenced on return.
     * Do not replay a command over changed firmware state. */
    if (!air_usb_selected(p,command|2,AIR_USB_BAR)) return AIR_USB_FENCE;
    if (!(command&2)) {
        pci_write_config16(p,4,command);
        if (!air_usb_selected(p,command,AIR_USB_BAR)) return AIR_USB_DECODE;
    }
    return result;
}
