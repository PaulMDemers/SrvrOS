/* Air7,2 storage pilot only. Recover one integrated controller. Do not
 * reconstruct downstream bridges or use a sibling's saved BAR. */
#include "air72_wake.h"
#include <srvros/intel_ggtt_window.h>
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

/* The reference Air's root resource inventory. These are lengths,
 * never addresses to program. No live BAR sizing or peer writes.
 * USB has a separate identity and command gate. */
struct air_root_resource {
    uint8_t devfn;
    uint16_t id;
    uint32_t class_rev;
    uint32_t bytes;
    uint8_t flags;
};
static const struct air_root_resource air_root[AIR_ROOT_COUNT]={
    {0x00,0x1604,0x06000009,0,0},
    {0x10,0x1626,0x03000009,0x1000000,4}, /* also aperture and I/O */
    {0x18,0x160c,0x04030009,0x4000,4},
    {0xa0,0x9cb1,0x0c033003,0x10000,4},
    {0xa8,0x9ce0,0x08010203,0x1000,0},
    {0xac,0x9ce6,0x0c800003,0x1000,0},
    {0xb0,0x9cba,0x07800003,0x20,4},
    {0xd8,0x9ca0,0x04030003,0x4000,4},
    {0xe0,0x9c90,0x060400e3,0,0},
    {0xe1,0x9c92,0x060400e3,0,0},
    {0xe2,0x9c94,0x060400e3,0,0},
    {0xe4,0x9c98,0x060400e3,0,0},
    {0xe5,0x9c9a,0x060400e3,0,0},
    {0xf8,0x9cc3,0x06010003,0,0},
    {0xfb,0x9ca2,0x0c050003,0x100,4}, /* also I/O */
    {0xfe,0x9ca4,0x11800003,0x1000,4}
};

static bool air_usb_overlap(uint64_t base, uint64_t limit) {
    uint64_t usb=AIR_USB_BAR & ~0xfull;
    return base<=limit && base<usb+0x10000 && limit>=usb;
}

static unsigned air_endpoint_range(uint32_t lo,uint32_t hi,uint32_t bytes,unsigned flags) {
    if (!bytes) return (lo || hi) ? AIR_ROOT_IDENTITY : 0;
    if ((lo&(bytes-1))!=flags || hi>=128 || (hi && !(flags&4))) return AIR_ROOT_IDENTITY;
    uint64_t base=((uint64_t)hi<<32)|(lo&~15u);
    return air_usb_overlap(base,base+bytes-1) ? AIR_ROOT_ENDPOINT : 0;
}

static unsigned air_endpoint_window(const struct air_root_resource *r,const uint32_t *bar,uint8_t msac) {
    unsigned result=air_endpoint_range(bar[0],bar[1],r->bytes,r->flags);
    if (result) return result;
    bool graphics=r->id==0x1626;
    /* I/O space is disjoint, but do not accept a new memory BAR here. */
    if (graphics || r->id==0x9ca2) {
        if ((bar[4]&(graphics ? 63u : 31u))!=1 || bar[4]>>16) return AIR_ROOT_IDENTITY;
    } else if (bar[4]) return AIR_ROOT_IDENTITY;
    if (bar[5]) return AIR_ROOT_IDENTITY;
    if (!graphics) return (bar[2] || bar[3]) ? AIR_ROOT_IDENTITY : 0;
    uint64_t base,bytes;
    if (!intel_ggtt_aperture(msac,((uint64_t)bar[3]<<32)|bar[2],&base,&bytes))
        return AIR_ROOT_IDENTITY;
    return air_usb_overlap(base,base+bytes-1) ? AIR_ROOT_ENDPOINT : 0;
}

/* Type 1 memory limits include the last MiB. Base above limit means
 * the window is disabled. Decode both halves of 64-bit prefetch ranges. */
static bool air_bridge_clear(uint32_t memory,uint32_t pref,uint32_t high_base,uint32_t high_limit) {
    if (memory&0x000f000f) return false;
    uint64_t base=(uint64_t)(memory&0xfff0)<<16;
    uint64_t limit=(memory&0xfff00000u)|0xfffffu;
    if (air_usb_overlap(base,limit)) return false;
    unsigned type=pref&0x000f000f;
    if (type!=0x00010001 && (type || high_base || high_limit)) return false;
    base=((uint64_t)high_base<<32)|((uint64_t)(pref&0xfff0)<<16);
    limit=((uint64_t)high_limit<<32)|(pref&0xfff00000u)|0xfffffu;
    return !air_usb_overlap(base,limit);
}

static unsigned air_root_window(const struct pci_device *p,const struct air_root_resource *r) {
    bool bridge=(r->class_rev>>16)==0x0604;
    if (!p || p->bus || p->device!=r->devfn>>3 || p->function!=(r->devfn&7) ||
        p->vendor_id!=0x8086 || p->device_id!=r->id || (p->header_type&127)!=(unsigned)bridge ||
        pci_read_config32(p,0)!=((uint32_t)r->id<<16|0x8086) ||
        pci_read_config32(p,8)!=r->class_rev || pci_read_config8(p,0xe)!=p->header_type)
        return AIR_ROOT_IDENTITY;
    uint16_t command=pci_read_config16(p,4);
    if (command==UINT16_MAX) return AIR_ROOT_IDENTITY;
    if (!(command&2)) return pci_read_config16(p,4)==command ? 0 : AIR_ROOT_IDENTITY;

    /* Reject enabled expansion ROMs and any torn resource snapshot.
     * The bridge bus and I/O registers can include volatile status. */
    unsigned rom=bridge ? 0x38 : 0x30;
    if (pci_read_config32(p,rom)&1) return AIR_ROOT_IDENTITY;
    uint8_t msac=r->id==0x1626 ? pci_read_config8(p,0x62) : 0;
    if (msac==UINT8_MAX) return AIR_ROOT_IDENTITY;
    uint32_t word[6];
    for (unsigned i=0;i<6;i++) {
        unsigned offset=0x10+4*i+(bridge && i>=2 ? 8 : 0);
        word[i]=pci_read_config32(p,offset);
    }
    for (unsigned i=0;i<6;i++) {
        unsigned offset=0x10+4*i+(bridge && i>=2 ? 8 : 0);
        if (word[i]!=pci_read_config32(p,offset)) return AIR_ROOT_IDENTITY;
    }
    if (pci_read_config16(p,4)!=command || (pci_read_config32(p,rom)&1)) return AIR_ROOT_IDENTITY;
    if (r->id==0x1626 && pci_read_config8(p,0x62)!=msac) return AIR_ROOT_IDENTITY;
    if (!bridge) return air_endpoint_window(r,word,msac);
    if (word[0] || word[1]) return AIR_ROOT_IDENTITY;
    return air_bridge_clear(word[2],word[3],word[4],word[5]) ? 0 : AIR_ROOT_BRIDGE;
}

static unsigned air_usb_window(const struct air_routes *s) {
    if (!s->captured || s->command[AIR_USB_INDEX]!=2 || pci_device_count()!=AIR_FUNCTIONS)
        return AIR_ROOT_IDENTITY;
    for (unsigned i=0;i<AIR_ROOT_COUNT;i++) {
        if (i==AIR_USB_INDEX) continue;
        unsigned result=air_root_window(pci_device_at(i),air_root+i);
        if (result) return result;
    }
    return 0;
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

/* Inventory only the root bus, including disabled resources. A changed
 * bus number makes the old downstream addresses untrustworthy. */
static unsigned air_root_changes(const struct air_routes *s) {
    if (air_usb_window(s)) return AIR_ROOT_POST;
    bool endpoint_changed=false,bridge_changed=false;
    unsigned bridges=0;
    for (unsigned i=0;i<AIR_ROOT_COUNT;i++) {
        if (i==AIR_USB_INDEX) continue;
        const struct pci_device *p=pci_device_at(i);
        if (!p) return AIR_ROOT_POST;
        bool bridge=(p->header_type&127)==1;
        for (unsigned k=0;k<(bridge?2u:6u);k++) {
            uint32_t bar=pci_read_config32(p,0x10+4*k);
            if (bar==UINT32_MAX) return AIR_ROOT_POST;
            if (bar==p->bar[k]) continue;
            if (bridge) bridge_changed=true;
            else endpoint_changed=true;
        }
        if (!bridge) continue;
        if (bridges>=AIR_BRIDGES) return AIR_ROOT_POST;
        for (unsigned k=0;k<7;k++) {
            uint32_t v=pci_read_config32(p,0x18+4*k);
            if (k==1) v&=0xffff; /* exclude secondary status */
            if (v!=s->window[bridges][k]) bridge_changed=true;
        }
        bridges++;
    }
    if (bridges!=5 || air_usb_window(s)) return AIR_ROOT_POST;
    if (bridge_changed) return endpoint_changed ? AIR_ROOT_BOTH : AIR_ROOT_BRIDGE_CHANGE;
    return endpoint_changed ? AIR_ROOT_BAR_CHANGE : AIR_ROOT_SAME;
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
        if (!air_usb_selected(p,fenced|2,AIR_USB_BAR)) return AIR_USB_FENCE;
        switch (xhci_air72_reset(p)) {
        case XHCI_AIR_RESET_REFUSED: result=AIR_USB_PROBE; break;
        case XHCI_AIR_LEGACY: result=AIR_USB_LEGACY; break;
        case XHCI_AIR_BIOS: result=AIR_USB_BIOS; break;
        case XHCI_AIR_SMI: result=AIR_USB_SMI; break;
        case XHCI_AIR_TIMEOUT: result=AIR_USB_TIMEOUT; break;
        case XHCI_AIR_POST_RESET: result=AIR_USB_POST; break;
        case XHCI_AIR_STALE: result=AIR_USB_STALE; break;
        case XHCI_AIR_RESET_OK:
            if (!air_usb_selected(p,fenced|2,AIR_USB_BAR)) return AIR_USB_FENCE;
            result=air_root_changes(s);
            break;
        }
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
