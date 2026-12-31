static bool air_usb_recheck(const struct air_routes *s,uint16_t command) {
    struct air_root_image image[AIR_ROOT_COUNT]={0};
    return air_root_image_check(s,image,command,true) && air_root_matches_saved(s,image) &&
        air_root_image_check(s,image,command,false);
}

/* A successful transfer keeps the new generation live. On failure
 * return decode only after the driver has withdrawn bus mastering. */
static unsigned air_command_probe(const struct air_routes *s) {
    const struct pci_device *p=pci_device_at(AIR_USB_INDEX);
    if (!air_usb_identity(p) || !air_dma_ready() || !scheduler_s3_parked() ||
        !lapic_periodic_timer_paused()) return 23;
    uint16_t command=pci_read_config16(p,4);
    if ((command&~0x402u) || !air_usb_recheck(s,command)) return 23;
    if (!(command&2)) pci_write_config16(p,4,command|2);
    unsigned signal=23;
    if (air_usb_recheck(s,command|2)) {
        switch (xhci_air72_command(p,air_dma_ready)) {
        case XHCI_AIR_BIND: case XHCI_AIR_RUN: signal=31; break;
        case XHCI_AIR_COMPLETION: signal=32; break;
        case XHCI_AIR_STOP: signal=24; break;
        case XHCI_AIR_LINK: signal=33; break;
        case XHCI_AIR_DESCRIPTOR: signal=33; break;
        case XHCI_AIR_SERIAL: signal=41; break;
        case XHCI_AIR_ENDPOINTS: case XHCI_AIR_MEDIA: signal=42; break;
        case XHCI_AIR_WORKSPACE: signal=43; break;
        case XHCI_AIR_RECEIPT: signal=34; break;
        case XHCI_AIR_FINAL: signal=24; break;
        case XHCI_AIR_DONE:
            return air_usb_recheck(s,command|6) && air_dma_ready() && scheduler_s3_parked() &&
                lapic_periodic_timer_paused() ? 0 : 24;
        }
    }
    if (!air_usb_selected(p,command|2,AIR_USB_BAR)) return 24;
    if (!(command&2)) pci_write_config16(p,4,command);
    if (!air_usb_recheck(s,command) || !scheduler_s3_parked() ||
        !lapic_periodic_timer_paused()) return 24;
    return signal;
}

/* The last register check can fail after the USB driver cleared
 * bus mastering but before it reached the platform callback. Do not
 * run the live-controller shutdown on an already halted controller. */
static bool air_abort_fenced(const struct pci_device *p) {
    return air_dma_ready() && air_usb_selected(p,2,AIR_USB_BAR) &&
        xhci_air72_wake(p)==XHCI_AIR_MATCH && air_usb_selected(p,2,AIR_USB_BAR) && air_dma_ready();
}

/* Awake refusal only. No firmware ran, so no PCI repair is permissible.
 * Consume the fresh arena once, using the same disk checks as wake. */
static bool air_abort_rebuild(struct air_routes *s,struct air_peer_hold *hold) {
    const struct pci_device *p=pci_device_at(AIR_USB_INDEX);
    if (!s->retained || !hold->retained || !hold->wlan_parked || !scheduler_s3_parked() ||
        !lapic_periodic_timer_paused() || !air_dma_ready() || !air_peers_check(hold,false) ||
        !air_routes_check(s,false) || !air_usb_recheck(s,2) ||
        xhci_air72_reset(p,false,NULL)!=XHCI_AIR_RESET_OK || !air_dma_ready() ||
        !air_peers_check(hold,false) || !air_routes_check(s,false)) return false;
    return !air_command_probe(s);
}
