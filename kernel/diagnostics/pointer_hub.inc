/* A normal worker pass can leave one asynchronous hub GET_STATUS
 * outstanding. Match its final Status TRB without mutating control state.
 * A changed port or a reply that could quarantine a live child must wait. */
static struct xhci_device *pointer_hub(const struct xhci_trb *e,unsigned port) {
    if (((e->control>>10)&63)!=XHCI_TRB_TYPE_TRANSFER_EVENT ||
        (e->control&4) || ((e->control>>16)&31)!=1 || e->status!=(1u<<24)) return NULL;
    struct xhci_device *d=device_by_slot(e->control>>24);
    if (!d || d->vendor_id!=0x0a5c || d->product_id!=0x4500 || d->port_id!=port ||
        d->parent_slot_id || d->route_string || d->hub_ports!=3 || !d->configured ||
        !d->addressed || d->removed || d->retiring || d->ep0_quarantined ||
        !d->hub_status_pending || !d->control_pending || d->control_failed ||
        d->control_short || d->control_td_count!=3 || d->tt_cleanup_owner ||
        !d->descriptor_buffer || !d->hub_poll_port || d->hub_poll_port>3) return NULL;
    uint64_t address=e->parameter_low|((uint64_t)e->parameter_high<<32);
    return address && address==d->control_td[2] ? d : NULL;
}

static bool pointer_quiet(const struct xhci_device *hub) {
    const volatile uint8_t *s=hub->descriptor_buffer;
    if (s[2] || s[3] || (s[0]&0x1c)) return false;
    if ((s[0]&3)==3) return true;
    for (unsigned i=0;i<XHCI_MAX_DEVICES;i++) {
        const struct xhci_device *d=xhci.devices+i;
        if (d->present && d->parent_slot_id==hub->slot_id &&
            d->hub_port_id==hub->hub_poll_port) return false;
    }
    return true;
}
