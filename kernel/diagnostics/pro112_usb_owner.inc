/* Observe only the already mapped Pro11,2 xHCI registers. Never follow
 * a read-back address. A refusal ends observation, not recovery logging. */
struct owner_row {
    uint64_t us, dcbaa, erst, erdp;
    uint32_t legacy, control, command, status, iman, size;
};
static struct {
    uint64_t offset, op, rt, mapping;
    uint32_t header;
    unsigned next, fault;
    struct owner_row rows[9];
} usb_owner;

static bool owner_refuse(unsigned fault) {
    if (!usb_owner.fault) usb_owner.fault=fault;
    return false;
}

static bool owner_device(void) {
    const struct pci_device *p=xhci.pci;
    return p && !p->bus && p->device==20 && !p->function && p->vendor_id==0x8086 &&
        p->device_id==0x8c31 && xhci.mmio_phys==0xa0a00000 && xhci.mmio_virt &&
        xhci.hci_version==0x100 && xhci.port_count==21 && xhci.max_slots==32 &&
        xhci.op_base==xhci.cap_length && xhci.op_base>=32 && !(xhci.op_base&3) &&
        xhci.rt_base==xhci.rts_off && xhci.rt_base>=xhci.op_base+0x400+21*16 &&
        !(xhci.rt_base&31) && xhci.rt_base<=XHCI_MMIO_MAP_SIZE-64;
}

/* Use the capability the normal handoff actually visited. Do not probe
 * a guessed offset or activate on VM, ordinary or failed preflight paths. */
static void owner_legacy(uint64_t offset,uint32_t header) {
    uint64_t pages;
    if (!pro112_usb_issued(&pages)) return;
    if (usb_owner.offset || pages || !owner_device() || (header&255)!=XHCI_EXT_CAP_LEGACY ||
        offset<32 || (offset&3) || offset>XHCI_MMIO_MAP_SIZE-8) {
        owner_refuse(1);
        return;
    }
    usb_owner.offset=offset;
    usb_owner.header=header&0xffff;
    usb_owner.mapping=xhci.mmio_virt;
    usb_owner.op=xhci.op_base;
    usb_owner.rt=xhci.rt_base;
}

static bool owner_pointer(uint64_t offset,uint64_t *out) {
    uint32_t hi=mmio_read32(offset+4);
    if (hi) return false; /* Every permitted page lies below 4 GiB. */
    *out=mmio_read32(offset);
    return *out!=UINT32_MAX && mmio_read32(offset+4)==hi;
}

static bool owner_runtime(struct owner_row *r) {
    uint64_t intr=xhci.rt_base+XHCI_INTR0;
    r->iman=mmio_read32(intr+XHCI_INTR_IMAN);
    if (r->iman&~1u) return owner_refuse(7);
    r->size=mmio_read32(intr+XHCI_INTR_ERSTSZ);
    if (r->size!=1) return owner_refuse(8);
    if (!owner_pointer(xhci.op_base+XHCI_OP_DCBAAP,&r->dcbaa) ||
        r->dcbaa!=xhci.dcbaa_phys) return owner_refuse(9);
    if (!owner_pointer(intr+XHCI_INTR_ERSTBA,&r->erst) ||
        r->erst!=xhci.erst_phys) return owner_refuse(10);
    if (!owner_pointer(intr+XHCI_INTR_ERDP,&r->erdp) ||
        r->erdp!=xhci.event_ring_phys+xhci.event_dequeue*sizeof(struct xhci_trb))
        return owner_refuse(11);
    return true;
}

static bool owner_read(struct owner_row *r,bool live) {
    r->legacy=mmio_read32(usb_owner.offset);
    if ((r->legacy&0xffff)!=usb_owner.header || !(r->legacy&XHCI_LEGACY_OS_OWNED) ||
        (r->legacy&XHCI_LEGACY_BIOS_OWNED)) return owner_refuse(3);
    r->control=mmio_read32(usb_owner.offset+4);
    if (r->control & (0xffffu & ~XHCI_LEGACY_PRESERVE)) return owner_refuse(4);
    r->command=op_read32(XHCI_OP_USBCMD);
    if ((r->command&(XHCI_USBCMD_HCRST|XHCI_USBCMD_INTE|XHCI_USBCMD_RUN))!=
        (live ? XHCI_USBCMD_RUN : 0)) return owner_refuse(5);
    r->status=op_read32(XHCI_OP_USBSTS);
    if ((r->status&(XHCI_USBSTS_HCH|XHCI_USBSTS_CNR|(1u<<2)|(1u<<12)))!=
        (live ? 0 : XHCI_USBSTS_HCH)) return owner_refuse(6);
    return !live || owner_runtime(r);
}

/* Halt before the ordinary boot reset, ready after reset, enumeration,
 * then six observations with all doorbells closed. IRQs are already
 * masked at each live checkpoint. No reset, retry or new grant here. */
static bool owner_check(unsigned stage) {
    uint64_t pages,base=pro112_usb_issued(&pages);
    if (usb_owner.fault) return false;
    if (!base) return owner_refuse(2);
    bool live=stage>=2;
    if (stage>=9 || stage!=usb_owner.next || !usb_owner.offset || !owner_device() ||
        xhci.mmio_virt!=usb_owner.mapping || xhci.op_base!=usb_owner.op ||
        xhci.rt_base!=usb_owner.rt || !xhci.controller_owned || xhci.stopping ||
        (live ? (pages!=SPAN_PAGES || !xhci.operational || !span_roots() ||
                 xhci.event_dequeue>=XHCI_EVENT_TRB_COUNT ||
                 xhci.event_dequeue!=event_trace.totals.events%XHCI_EVENT_TRB_COUNT ||
                 logger_window.closed!=(stage>=3)) : (pages || xhci.operational)))
        return owner_refuse(2);
    struct owner_row *r=&usb_owner.rows[stage], other={0};
    r->us=timer_monotonic_us();
    if (!r->us || (stage && r->us<usb_owner.rows[stage-1].us) ||
        (stage>3 && r->us-usb_owner.rows[stage-1].us<10000)) return owner_refuse(12);
    if (!owner_read(r,live) || !owner_read(&other,live)) return false;
    if ((stage && r->legacy!=usb_owner.rows[0].legacy) || r->legacy!=other.legacy || r->control!=other.control ||
        r->command!=other.command || r->status!=other.status || r->iman!=other.iman ||
        r->dcbaa!=other.dcbaa || r->erst!=other.erst || r->erdp!=other.erdp ||
        timer_monotonic_us()-r->us>10000) return owner_refuse(13);
    usb_owner.next++;
    return true;
}

/* Keep this refusal separate so it cannot poison the logger's submission
 * accounting. The owner profile requires all nine matching pairs. */
static void owner_report(unsigned phase,bool ok) {
    if (!ok || usb_owner.fault || usb_owner.next!=(phase ? 9u : 3u)) {
        console_printf("pro112-usbowner: refused phase=%u stage=%u fault=%u\n",
            (uint64_t)phase,(uint64_t)usb_owner.next,(uint64_t)usb_owner.fault);
        return;
    }
    for (unsigned i=phase ? 3 : 0;i<usb_owner.next;i++) {
        const struct owner_row *r=&usb_owner.rows[i];
        console_printf("pro112-usbowner: stage=%u us=%u pairs=1 offset=%u legacy=%u control=%u command=%u status=%u iman=%u size=%u dcbaa=%u erst=%u erdp=%u writes=0\n",
            (uint64_t)i,r->us,usb_owner.offset,(uint64_t)r->legacy,(uint64_t)r->control,
            (uint64_t)r->command,(uint64_t)r->status,(uint64_t)r->iman,(uint64_t)r->size,
            r->dcbaa,r->erst,r->erdp);
    }
}

#ifdef SRVROS_PRO112_USBSTOP
#include "pro112_usb_stop.inc"
#endif
