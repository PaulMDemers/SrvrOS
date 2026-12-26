/* Local xHCI protocol ranges and the two observed workspace routes. */
static void link_fixture(bool ss) {
    unsigned before=writes;
    xhci.protocol_count=2;
    xhci.protocols[0]=(struct xhci_protocol){.first_port=1,.port_count=14,.revision=0x200};
    xhci.protocols[1]=(struct xhci_protocol){.first_port=16,.port_count=6,.revision=0x300};
    xhci.ports[4].protocol_index=1;
    xhci.ports[16].protocol_index=2;
    uint32_t *hs=&regs[(OP+port_offset(4))/4],*fast=&regs[(OP+port_offset(16))/4];
    *hs=0xe03;
    *fast=0x1203;
    assert(!logger_select() && !logger_port);
    *hs=0x2a0;
    xhci.protocols[1].first_port=15;
    assert(!logger_select());
    xhci.protocols[1].first_port=16;
    unsigned prior=reads;
    regs[OP/4+1]|=XHCI_USBSTS_CNR;
    logger_record(LINK_ENTRY);
    assert(reads==prior+2 && link_rows[LINK_ENTRY].ss==UINT32_MAX && link_rows[LINK_ENTRY].hs==UINT32_MAX);
    regs[OP/4+1]&=~XHCI_USBSTS_CNR;
    for (unsigned bit=0;bit<13;bit++) {
        if (bit==2 || bit==3) continue;
        *fast=0x1203^(1u<<bit);
        assert(!logger_candidate(logger_read()));
    }
    *fast=UINT32_MAX;
    assert(!logger_select());
    *fast=0x2a0;
    assert(!logger_select());
    *hs=0x603;
    assert(logger_candidate(logger_read())==5);
    *hs=ss ? 0x2a0 : 0xe03;
    *fast=ss ? 0x1203 : 0x2a0;
    assert(logger_select() && logger_port==(ss ? 17 : 5) && !logger_select());
    assert(writes==before);
}

static void link_descriptors(struct xhci_device *d) {
    /* Configuration bytes from 13fe:6700 on this unit at SuperSpeed. */
    const uint8_t config[]={9,2,44,0,1,1,0,128,63,9,4,0,0,2,8,6,80,0,
        7,5,129,2,0,4,0,6,48,3,0,0,0,7,5,2,2,0,4,0,6,48,3,0,0,0};
    if (logger_port==LOGGER_SS) {
        memcpy(d->descriptor_buffer,config,sizeof config);
        assert(parse_storage_config(d,sizeof config));
    } else {
        for (unsigned j=0;j<2;j++) {
            d->bulk_ep[j].packet=512;
            d->bulk_ep[j].dci=4-j;
        }
    }
    assert(logger_endpoints(d));
    for (unsigned j=0;j<2;j++) {
        struct xhci_bulk_endpoint *ep=&d->bulk_ep[j];
        ep->burst^=1; assert(!logger_endpoints(d)); ep->burst^=1;
        ep->packet^=1; assert(!logger_endpoints(d)); ep->packet^=1;
        ep->dci^=1; assert(!logger_endpoints(d)); ep->dci^=1;
    }
}
