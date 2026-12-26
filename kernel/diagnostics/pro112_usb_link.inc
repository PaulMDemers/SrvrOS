/* Private timer trial. The local protocol ranges are 1..14 and 16..21.
 * Linux SSP2 therefore corresponds to root 17. Read both candidates
 * before touching either. Never enumerate the other port. */
enum { LINK_ENTRY, LINK_OWNED, LINK_RESET, LINK_RUNNING, LINK_SCAN, LOGGER_SS=17 };
struct logger_link {
    uint64_t us;
    uint32_t command,status,hs,ss;
};
static struct logger_link link_rows[LINK_SCAN+1];

static bool logger_controller(void) {
    const struct xhci_protocol *hs=&xhci.protocols[0], *ss=&xhci.protocols[1];
    return owner_device() && xhci.protocol_count==2 &&
        hs->revision==0x200 && hs->first_port==1 && hs->port_count==14 && !hs->slot_type &&
        ss->revision==0x300 && ss->first_port==16 && ss->port_count==6 && !ss->slot_type &&
        xhci.ports[PRO112_PORT-1].protocol_index==1 && xhci.ports[LOGGER_SS-1].protocol_index==2;
}

static struct logger_link logger_read(void) {
    struct logger_link r={.us=timer_monotonic_us(),.hs=UINT32_MAX,.ss=UINT32_MAX};
    r.command=op_read32(XHCI_OP_USBCMD);
    r.status=op_read32(XHCI_OP_USBSTS);
    if (r.command!=UINT32_MAX && !(r.command&XHCI_USBCMD_HCRST) && !(r.status&XHCI_USBSTS_CNR)) {
        r.hs=op_read32(port_offset(PRO112_PORT-1));
        r.ss=op_read32(port_offset(LOGGER_SS-1));
    }
    return r;
}

static void logger_record(unsigned phase) {
    uint64_t pages;
    if (pro112_usb_issued(&pages) && logger_controller())
        link_rows[phase]=logger_read();
}

static void logger_report(void) {
    for (unsigned i=0;i<=LINK_SCAN;i++) {
        const struct logger_link *r=&link_rows[i];
        console_printf("pro112-link: phase=%u us=%u cmd=%x sts=%x p5=%x p17=%x\n",
                       (uint64_t)i,r->us,(uint64_t)r->command,(uint64_t)r->status,
                       (uint64_t)r->hs,(uint64_t)r->ss);
    }
}

/* Before reset a USB2 disk can report full speed. Require the measured
 * high speed after reset. Never reset an untrained SuperSpeed link. */
static unsigned logger_candidate(struct logger_link r) {
    if (r.hs==UINT32_MAX || r.ss==UINT32_MAX || !(r.command&XHCI_USBCMD_RUN) ||
        (r.command&XHCI_USBCMD_HCRST) ||
        (r.status&(XHCI_USBSTS_HCH|XHCI_USBSTS_CNR)) ||
        ((r.hs|r.ss)&(XHCI_PORTSC_PR|(1u<<31)))) return 0;
    if ((r.hs&XHCI_PORTSC_CCS) && !(r.ss&XHCI_PORTSC_CCS) &&
        (r.hs&XHCI_PORTSC_PP) && (port_speed(r.hs)==1 || port_speed(r.hs)==3)) return PRO112_PORT;
    if ((r.ss&XHCI_PORTSC_CCS) && !(r.hs&XHCI_PORTSC_CCS) && (r.ss&XHCI_PORTSC_PED) &&
        (r.ss&XHCI_PORTSC_PP) && port_speed(r.ss)==4 && !(r.ss&(15u<<5))) return LOGGER_SS;
    return 0;
}

static bool logger_select(void) {
    if (logger_port || !logger_controller() || usb_trace.failure || usb_owner.fault) return false;
    unsigned candidate=0,stable=0;
    for (unsigned i=0;i<100;i++) {
        struct logger_link r=logger_read();
        if (r.hs==UINT32_MAX || r.ss==UINT32_MAX || (r.hs&r.ss&XHCI_PORTSC_CCS)) return false;
        unsigned current=logger_candidate(r);
        if (candidate && current!=candidate) return false;
        candidate=current;
        if (candidate && ++stable==11) {
            logger_port=candidate;
            return true;
        }
        if (!wait_microframes(80)) return false;
    }
    return false;
}

static bool logger_endpoints(const struct xhci_device *d) {
    unsigned packet=logger_port==LOGGER_SS ? 1024 : 512;
    unsigned burst=logger_port==LOGGER_SS ? 3 : 0;
    for (unsigned i=0;i<2;i++)
        if (d->bulk_ep[i].dci!=4-i || d->bulk_ep[i].packet!=packet || d->bulk_ep[i].burst!=burst)
            return false;
    return true;
}
