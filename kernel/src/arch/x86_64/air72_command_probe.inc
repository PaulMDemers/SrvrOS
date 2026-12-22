static bool air_usb_recheck(const struct air_routes *s,uint16_t command) {
    struct air_root_image image[AIR_ROOT_COUNT]={0};
    return air_root_image_check(s,image,command,true) && air_root_matches_saved(s,image) &&
        air_root_image_check(s,image,command,false);
}

/* CPU0 is parked again. Borrow only the reset controller's memory
 * decode. The driver withdraws mastering before we return decode. */
static unsigned air_command_probe(const struct air_routes *s) {
    const struct pci_device *p=pci_device_at(AIR_USB_INDEX);
    if (!air_usb_identity(p) || !air_dma_ready() || !scheduler_s3_parked() ||
        !lapic_periodic_timer_paused()) return 34;
    uint16_t command=pci_read_config16(p,4);
    if ((command&~0x402u) || !air_usb_recheck(s,command)) return 34;
    if (!(command&2)) pci_write_config16(p,4,command|2);
    unsigned signal=34;
    if (air_usb_recheck(s,command|2)) {
        switch (xhci_air72_command(p,air_dma_ready)) {
        case XHCI_AIR_BIND: signal=41; break;
        case XHCI_AIR_RUN: signal=42; break;
        case XHCI_AIR_COMPLETION: signal=43; break;
        case XHCI_AIR_STOP: signal=33; break;
        case XHCI_AIR_DONE: signal=44; break;
        }
    }
    if (!air_usb_selected(p,command|2,AIR_USB_BAR)) return 33;
    if (!(command&2)) pci_write_config16(p,4,command);
    if (!air_usb_recheck(s,command) || !scheduler_s3_parked() ||
        !lapic_periodic_timer_paused()) return 33;
    return signal;
}
