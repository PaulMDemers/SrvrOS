/* Device and first configuration descriptors from the Air7,2 and Air6,1 USB trees.
 * No strings, MAC addresses, serial numbers or disk contents. Model
 * class requests and xHCI completions up to the SCSI driver boundary. */
static const uint8_t tree_05e3_0610[]={
    0x12,0x01,0x10,0x02,0x09,0x00,0x01,0x40,0xe3,0x05,0x10,0x06,0x63,0x06,0x01,0x02,
    0x00,0x01,0x09,0x02,0x19,0x00,0x01,0x01,0x00,0xe0,0x32,0x09,0x04,0x00,0x00,0x01,
    0x09,0x00,0x00,0x00,0x07,0x05,0x81,0x03,0x01,0x00,0x0c,
};
static const uint8_t tree_05e3_0608[]={
    0x12,0x01,0x00,0x02,0x09,0x00,0x01,0x40,0xe3,0x05,0x08,0x06,0x70,0x60,0x00,0x01,
    0x00,0x01,0x09,0x02,0x19,0x00,0x01,0x01,0x00,0xe0,0x32,0x09,0x04,0x00,0x00,0x01,
    0x09,0x00,0x00,0x00,0x07,0x05,0x81,0x03,0x01,0x00,0x0c,
};
static const uint8_t tree_1a86_8095[]={
    0x12,0x01,0x00,0x02,0x09,0x00,0x01,0x40,0x86,0x1a,0x95,0x80,0x10,0x13,0x00,0x02,
    0x00,0x01,0x09,0x02,0x19,0x00,0x01,0x01,0x00,0xe0,0x32,0x09,0x04,0x00,0x00,0x01,
    0x09,0x00,0x00,0x00,0x07,0x05,0x81,0x03,0x01,0x00,0x0c,
};
static const uint8_t tree_05e3_0626[]={
    0x12,0x01,0x20,0x03,0x09,0x00,0x03,0x09,0xe3,0x05,0x26,0x06,0x63,0x06,0x01,0x02,
    0x00,0x01,0x09,0x02,0x1f,0x00,0x01,0x01,0x00,0xe0,0x00,0x09,0x04,0x00,0x00,0x01,
    0x09,0x00,0x00,0x01,0x07,0x05,0x81,0x13,0x02,0x00,0x08,0x06,0x30,0x00,0x00,0x02,
    0x00,
};
static const uint8_t tree_abcd_1234[]={
    0x12,0x01,0x00,0x02,0x00,0x00,0x00,0x40,0xcd,0xab,0x34,0x12,0x00,0x01,0x01,0x02,
    0x03,0x01,0x09,0x02,0x20,0x00,0x01,0x01,0x00,0x80,0x32,0x09,0x04,0x00,0x00,0x02,
    0x08,0x06,0x50,0x00,0x07,0x05,0x01,0x02,0x00,0x02,0x00,0x07,0x05,0x81,0x02,0x00,
    0x02,0x00,
};
static const uint8_t tree_13fe_6700[]={
    0x12,0x01,0x10,0x02,0x00,0x00,0x00,0x40,0xfe,0x13,0x00,0x67,0x10,0x01,0x01,0x02,
    0x03,0x01,0x09,0x02,0x20,0x00,0x01,0x01,0x00,0x80,0x96,0x09,0x04,0x00,0x00,0x02,
    0x08,0x06,0x50,0x00,0x07,0x05,0x81,0x02,0x00,0x02,0x00,0x07,0x05,0x02,0x02,0x00,
    0x02,0x00,
};
static const uint8_t tree_13fe_6300[]={
    0x12,0x01,0x20,0x03,0x00,0x00,0x00,0x09,0xfe,0x13,0x00,0x63,0x10,0x01,0x01,0x02,
    0x03,0x01,0x09,0x02,0x2c,0x00,0x01,0x01,0x00,0x80,0x3f,0x09,0x04,0x00,0x00,0x02,
    0x08,0x06,0x50,0x00,0x07,0x05,0x81,0x02,0x00,0x04,0x00,0x06,0x30,0x03,0x00,0x00,
    0x00,0x07,0x05,0x02,0x02,0x00,0x04,0x00,0x06,0x30,0x03,0x00,0x00,0x00,
};
static const uint8_t tree_346d_5678[]={
    0x12,0x01,0x20,0x03,0x00,0x00,0x00,0x09,0x6d,0x34,0x78,0x56,0x20,0x03,0x01,0x02,
    0x03,0x01,0x09,0x02,0x2c,0x00,0x01,0x01,0x00,0x80,0x12,0x09,0x04,0x00,0x00,0x02,
    0x08,0x06,0x50,0x00,0x07,0x05,0x01,0x02,0x00,0x04,0x00,0x06,0x30,0x00,0x00,0x00,
    0x00,0x07,0x05,0x81,0x02,0x00,0x04,0x00,0x06,0x30,0x00,0x00,0x00,0x00,
};
static const uint8_t tree_0b95_1790[]={
    0x12,0x01,0x20,0x03,0x00,0x00,0x00,0x09,0x95,0x0b,0x90,0x17,0x00,0x02,0x01,0x02,
    0x03,0x03,0x09,0x02,0x46,0x00,0x01,0x01,0x00,0xa0,0x17,0x09,0x04,0x00,0x00,0x04,
    0xff,0xff,0x00,0x04,0x07,0x05,0x81,0x03,0x10,0x00,0x0b,0x06,0x30,0x00,0x00,0x00,
    0x00,0x07,0x05,0x82,0x02,0x00,0x04,0x00,0x06,0x30,0x05,0x00,0x00,0x00,0x07,0x05,
    0x03,0x02,0x00,0x04,0x00,0x06,0x30,0x02,0x00,0x00,0x00,0x07,0x05,0x05,0x02,0x00,
    0x04,0x00,0x06,0x30,0x02,0x00,0x00,0x00,
};

static const struct {
    uint8_t root,route;
    const uint8_t *descriptor;
} tree_nodes[]={
    {1,0,tree_05e3_0610},{1,4,tree_05e3_0608},{1,0x24,tree_abcd_1234},
    {2,0,tree_05e3_0610},{2,4,tree_1a86_8095},{2,0x34,tree_13fe_6700},
    {3,0,tree_05e3_0626},{3,1,tree_0b95_1790},{3,3,tree_13fe_6300},
    {4,0,tree_05e3_0626},{4,1,tree_346d_5678}
};
static bool air61_model;
static const uint8_t tree_13fe_6700_ss[]={
    0x12,0x01,0x20,0x03,0x00,0x00,0x00,0x09,0xfe,0x13,0x00,0x67,0x10,0x01,0x01,0x02,
    0x03,0x01,0x09,0x02,0x2c,0x00,0x01,0x01,0x00,0x80,0x3f,0x09,0x04,0x00,0x00,0x02,
    0x08,0x06,0x50,0x00,0x07,0x05,0x81,0x02,0x00,0x04,0x00,0x06,0x30,0x03,0x00,0x00,
    0x00,0x07,0x05,0x02,0x02,0x00,0x04,0x00,0x06,0x30,0x03,0x00,0x00,0x00,
};
static unsigned tree_slots,tree_depths;
static bool tree_nested_ss;
static uint32_t tree_status[16][5];

static const uint8_t *tree_find(unsigned root,uint32_t route) {
    if(air61_model) {
        if(root==1 && !route)return tree_05e3_0610;
        if(root==3 && !route)return tree_05e3_0626;
        if(root==3 && (route==3 || route==4))return tree_13fe_6700_ss;
        return NULL;
    }
    /* Repeat with a second SuperSpeed tier and a changed disk route. */
    if(tree_nested_ss && root==4 && route==1)return tree_05e3_0626;
    if(tree_nested_ss && root==4 && route==0x31)return tree_346d_5678;
    for(unsigned i=0;i<sizeof tree_nodes/sizeof tree_nodes[0];i++)
        if(tree_nodes[i].root==root && tree_nodes[i].route==route)return tree_nodes[i].descriptor;
    return NULL;
}

static void tree_doorbell(uint64_t offset,uint32_t value) {
    if(offset<xhci.db_base || offset>xhci.db_base+4*15)return;
    uint64_t ptr;
    unsigned slot,type;
    if(offset==xhci.db_base) {
        unsigned i=(xhci.command_enqueue+XHCI_TRB_COUNT-2)%(XHCI_TRB_COUNT-1);
        struct xhci_trb *cmd=xhci.command_ring+i;
        unsigned op=(cmd->control>>10)&63;
        slot=cmd->control>>24;
        if(op==XHCI_TRB_TYPE_ENABLE_SLOT)slot=++tree_slots;
        else {
            struct xhci_device *d=device_by_slot(slot);
            assert(d && (op==XHCI_TRB_TYPE_ADDRESS_DEVICE || op==XHCI_TRB_TYPE_CONFIGURE_ENDPOINT));
            uint32_t slot0=context_read32(d->input_context,1,0);
            assert((slot0&0xfffff)==d->route_string && ((slot0>>20)&15)==d->speed);
            assert(!context_read32(d->input_context,1,2));
            for(unsigned w=0;w<3;w++)
                context_write32(d->output_context,0,w,context_read32(d->input_context,1,w));
        }
        ptr=xhci.command_ring_phys+16*i;
        type=33u<<10;
    } else {
        slot=(offset-xhci.db_base)/4;
        struct xhci_device *d=device_by_slot(slot);
        assert(d && value==1);
        const uint8_t *dev=tree_find(d->port_id,d->route_string);
        assert(dev && slot<16);
        const struct xhci_trb *td=(const void *)(uintptr_t)d->control_td[0];
        unsigned req=(td->parameter_low>>8)&255,feature=td->parameter_low>>16;
        unsigned port=td->parameter_high&65535,len=td->parameter_high>>16;
        assert(port<=4);
        uint32_t *status=&tree_status[slot][port];
        switch(req) {
        case USB_REQ_GET_DESCRIPTOR:
            if(feature==0x100) {
                assert(len==8 || len==18);
                memcpy(d->descriptor_buffer,dev,len);
            } else if(feature==0x200) {
                assert(len==9 || len==dev[20]);
                memcpy(d->descriptor_buffer,dev+18,len);
            } else {
                bool ss=d->speed==4;
                assert(feature==(ss?0x2a00:0x2900) && len==(ss?12:8));
                uint8_t desc[12]={ss?12:9,ss?0x2a:0x29,4,1,0,50};
                memcpy(d->descriptor_buffer,desc,len);
            }
            break;
        case USB_REQ_SET_CONFIGURATION: assert(feature==1);break;
        case USB_REQ_SET_HUB_DEPTH:
            assert((td->parameter_low&255)==0x20 && !port && !len && d->speed==4);
            assert(feature==(d->route_string?1u:0u));
            tree_depths++;
            break;
        case USB_REQ_SET_FEATURE:
            if(feature==USB_FEATURE_PORT_POWER) {
                *status=d->speed==4?0x200:0x100;
                if(tree_find(d->port_id,child_route_string(d->route_string,port)))
                    *status|=0x10001|(d->speed==4?USB_SS_CHANGE_LINK_STATE:0);
            } else {
                assert(feature==USB_FEATURE_PORT_RESET && !(*status>>16));
                *status|=0x100002|(d->speed==3?0x400:0);
            }
            break;
        case USB_REQ_CLEAR_FEATURE:
            assert(feature==16 || feature==20 || (d->speed==4 && feature==25));
            *status&=~(1u<<(feature==25?22:feature));
            break;
        case USB_REQ_GET_STATUS:
            assert(len==4 && port);
            memcpy(d->descriptor_buffer,status,4);
            break;
        default: abort();
        }
        ptr=d->control_td[d->control_td_count-1];
        type=(32u<<10)|(1u<<16);
    }
    xhci.event_ring[xhci.event_dequeue]=(struct xhci_trb){.parameter_low=ptr,.parameter_high=ptr>>32,
        .status=1u<<24,.control=type|(slot<<24)|xhci.event_cycle};
}

static void start_usb_tree(bool runtime) {
    stop_fixture();
    static uint64_t dcbaa[16];
    memset(dcbaa,0,sizeof dcbaa);
    xhci.dcbaa=dcbaa;xhci.max_slots=15;xhci.port_count=4;
    tree_slots=tree_depths=0;
    usb_tree_model=true;native_boundary_mmio_hook=tree_doorbell;
    hotplug_enumerating=runtime;
    for(unsigned p=0;p<4;p++) {
        if(!tree_find(p+1,0))continue;
        uint32_t state=XHCI_PORTSC_CCS|XHCI_PORTSC_PED|((p<2?3u:4u)<<10);
        *(uint32_t *)(registers+xhci.op_base+port_offset(p))=xhci.ports[p].portsc=state;
        assert(enumerate_port(p));
    }
    hotplug_enumerating=false;
    if(runtime) {
        assert(tree_slots==(air61_model?2u:4u) && !hotplug_hub(&xhci.devices[0],xhci.devices[0].hub_insert_after-1));
        unsigned ports=air61_model?8:24+4*tree_nested_ss;
        for(unsigned pass=0;pass<ports;pass++) {
            unsigned i=0;
            while(i<tree_slots && !hotplug_hub(&xhci.devices[i],UINT64_MAX))i++;
            assert(i<tree_slots);
        }
    }
}

static void test_usb_tree(void) {
    for(unsigned test=0;test<3;test++) {
        bool runtime=test!=0;
        tree_nested_ss=test==2;
        unsigned extra=tree_nested_ss;
        start_usb_tree(runtime);
        assert(tree_slots==11+extra && tree_depths==2+extra && xhci.hubs_seen==6+extra && xhci.hub_ports_powered==24+4*extra);
        assert(xhci.addressed_devices==11+extra && xhci.configured_devices==10+extra && xhci.routed_devices==7+extra);
        unsigned disks=0;
        for(unsigned i=0;i<tree_slots;i++) {
            struct xhci_device *d=&xhci.devices[i];
            if(!d->bulk_ep[0].dci)continue;
            disks++;
            assert(d->media_pending==runtime && d->boot_media==!runtime);
            assert(d->ep0_max_packet==(d->speed==4?512:64));
            for(unsigned ep=0;ep<2;ep++) {
                assert(d->bulk_ep[ep].packet==(d->speed==4?1024:512));
                assert(d->bulk_ep[ep].burst==(d->product_id==0x6300?3:0));
            }
            if(d->speed==4) {
                uint32_t tt;
                assert(device_tt_context(d,&tt) && !tt);
                d->route_string^=1;assert(!device_tt_context(d,&tt));d->route_string^=1;
                d->speed=3;assert(!device_tt_context(d,&tt));d->speed=4;
            }
        }
        assert(disks==4);
        usb_tree_model=false;native_boundary_mmio_hook=NULL;
    }
    /* One physical hub with USB 2 and SuperSpeed branches and two identical disks. */
    tree_nested_ss=false;
    air61_model=true;
    for(unsigned runtime=0;runtime<=1;runtime++) {
        start_usb_tree(runtime);
        assert(tree_slots==4 && tree_depths==1 && xhci.hubs_seen==2);
        assert(xhci.addressed_devices==4 && xhci.configured_devices==4);
        unsigned routes=0;
        for(unsigned i=0;i<tree_slots;i++) {
            struct xhci_device *d=&xhci.devices[i];
            if(!d->bulk_ep[0].dci)continue;
            assert(d->vendor_id==0x13fe && d->product_id==0x6700 && d->speed==4);
            assert(d->port_id==3 && d->route_string==d->hub_port_id);
            assert(d->hub_port_id==3 || d->hub_port_id==4);
            routes|=1u<<d->hub_port_id;
            assert(d->media_pending==runtime && d->boot_media==!runtime);
            for(unsigned ep=0;ep<2;ep++)assert(d->bulk_ep[ep].packet==1024 && d->bulk_ep[ep].burst==3);
        }
        assert(routes==((1u<<3)|(1u<<4)));
        usb_tree_model=false;native_boundary_mmio_hook=NULL;
    }
    air61_model=false;
    puts("Air6,1: PASS captured 05e3:0610 and 05e3:0626, dual 13fe:6700 SuperSpeed BOT handoff on ports 3/4, boot and insertion");
    struct xhci_device *hub=control_fixture();
    hub->speed=4;hub->hub_ports=4;
    assert(hub_port_live(hub,0x203) && hub_port_live(hub,0x243|USB_SS_CHANGE_LINK_STATE));
    assert(!hub_port_live(hub,0x103) && !hub_port_live(hub,0x603) && !hub_port_live(hub,0x263));
    assert(!hub_port_live(hub,0x203|USB_SS_CHANGE_CONFIG_ERROR));
    struct xhci_device *child=&xhci.devices[1];
    *child=(struct xhci_device){.present=true,.slot_id=2,.port_id=1,.parent_slot_id=1,.hub_port_id=3};
    hotplug_enabled=true;
    apply_hub_port_status(hub,3,0x10203);
    assert(child->removed && !hub->removed && hub->hub_insertions==(1u<<3));
    hotplug_enabled=false;
    puts("xhci-usb-tree: PASS six hubs, four BOT drives, independent sibling, startup, delayed ports and nested SuperSpeed");
}
