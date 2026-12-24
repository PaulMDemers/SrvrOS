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
static const uint8_t tree_13fe_6300_hs[]={
    0x12,0x01,0x10,0x02,0x00,0x00,0x00,0x40,0xfe,0x13,0x00,0x63,0x10,0x01,0x01,0x02,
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
static enum { TREE_OK, PREFIX_ONCE, PREFIX_ALWAYS, PORT_CHANGE, PARENT_CHANGE, POWER_LOST, DISCONNECTED, DISABLE_LOST, FULL_TIMEOUT, BAD_RETRY_PACKET, SHORT_RETRY, SLOW_RETRY, DEADLINE_RETRY, FROZEN_RETRY, DEFAULT_SHORT, DEFAULT_CHANGE, DEFAULT_TIMEOUT, IDENTITY_CHANGE, PREFIX_RUNTIME, NESTED_START, NESTED_CHANGE } tree_fault;
static unsigned tree_defaults,tree_port_disables;
static unsigned tree_first_reads,tree_disables,tree_resets;
static uint32_t tree_status[16][5];

static const uint8_t *tree_find(unsigned root,uint32_t route) {
    if(air61_model) {
        if(root==1 && !route)return tree_05e3_0610;
        if(root==3 && !route)return tree_05e3_0626;
        if(root==3 && (route==3 || route==4))return tree_13fe_6700_ss;
        return NULL;
    }
    if(tree_fault==NESTED_START && root==2) {
        if(route==1)return tree_13fe_6700;
        if(route==4)return NULL;
    }
    if(tree_fault && root==1) {
        if(route==2)return tree_05e3_0608;
        if(route==0x32)return tree_13fe_6300_hs;
        if(route==4)return NULL;
    }
    /* Repeat with a second SuperSpeed tier and a changed disk route. */
    if(tree_nested_ss && root==4 && route==1)return tree_05e3_0626;
    if(tree_nested_ss && root==4 && route==0x31)return tree_346d_5678;
    for(unsigned i=0;i<sizeof tree_nodes/sizeof tree_nodes[0];i++)
        if(tree_nodes[i].root==root && tree_nodes[i].route==route)return tree_nodes[i].descriptor;
    return NULL;
}

/* A completion beyond the ordinary poll limit is valid only inside
 * the deferred boot window. Use the actual queued status TRB. */
static struct xhci_device *tree_waiting;
static uint64_t tree_wait_at;
static void tree_late_reply(void) {
    struct xhci_device *d=tree_waiting;
    if(!d || test_time-tree_wait_at<1500000 || tree_fault!=SLOW_RETRY)return;
    uint64_t ptr=d->control_td[d->control_td_count-1];
    xhci.event_ring[xhci.event_dequeue]=(struct xhci_trb){
        .parameter_low=ptr,.parameter_high=ptr>>32,.status=1u<<24,
        .control=(32u<<10)|(1u<<16)|((uint32_t)d->slot_id<<24)|xhci.event_cycle};
    tree_waiting=NULL;
}

static void tree_doorbell(uint64_t offset,uint32_t value) {
    if(offset<xhci.db_base || offset>xhci.db_base+4*15)return;
    uint64_t ptr;
    unsigned slot,type,cc=1;
    if(offset==xhci.db_base) {
        unsigned i=(xhci.command_enqueue+XHCI_TRB_COUNT-2)%(XHCI_TRB_COUNT-1);
        struct xhci_trb *cmd=xhci.command_ring+i;
        unsigned op=(cmd->control>>10)&63;
        slot=cmd->control>>24;
        if(op==XHCI_TRB_TYPE_ENABLE_SLOT)slot=++tree_slots;
        else if(op==XHCI_TRB_TYPE_DISABLE_SLOT) {
            struct xhci_device *d=device_by_slot(slot);
            assert(d && d->route_string==0x32 && d->removed && xhci.dcbaa[slot]);
            if(!tree_disables)assert(d->control_pending && !d->control_success && !freed);
            else assert(tree_disables==1 && tree_defaults==1 && !d->addressed && freed==4);
            tree_disables++;
            if(tree_fault==DISABLE_LOST)return;
        } else {
            struct xhci_device *d=device_by_slot(slot);
            assert(d && (op==XHCI_TRB_TYPE_ADDRESS_DEVICE || op==XHCI_TRB_TYPE_CONFIGURE_ENDPOINT));
            if(op==XHCI_TRB_TYPE_ADDRESS_DEVICE) {
                bool bsr=(cmd->control&XHCI_ADDRESS_BSR)!=0;
                assert(bsr==(d->retry_full_descriptor && !d->control_success));
                if(d->retry_full_descriptor) {
                    assert(d->route_string==0x32 && !d->addressed && tree_disables==1);
                    assert(tree_resets==(bsr?2u:3u) && d->ep0_enqueue==(bsr?0u:3u));
                    assert(context_read32(d->input_context,2,2)==(uint32_t)(d->ep0_ring_phys+(bsr?0:48)+1));
                    if(bsr)tree_defaults++;
                }
            }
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
        if(strict_control.device) {
            assert(strict_control.device==d && dev==tree_13fe_6300_hs && !d->addressed && tree_defaults==1);
            const struct xhci_trb *setup=(const void *)(uintptr_t)strict_control.setup;
            assert(setup->parameter_low==0x01000680 && setup->parameter_high==(64u<<16));
            assert(strict_control.length==64 && strict_control.data_in);
            if(tree_fault==DEFAULT_TIMEOUT)return;
            memcpy(d->descriptor_buffer,dev,18);
            if(tree_fault==DEFAULT_CHANGE)tree_status[2][3]|=1u<<16;
            unsigned i=xhci.event_dequeue;
            assert(i+1<XHCI_EVENT_TRB_COUNT);
            for(unsigned k=0;k<2;k++) {
                uint64_t trb=k?strict_control.status:strict_control.data;
                xhci.event_ring[i+k]=(struct xhci_trb){.parameter_low=trb,.parameter_high=trb>>32,
                    .status=k?1u<<24:(13u<<24)|(tree_fault==DEFAULT_SHORT?47u:46u),
                    .control=(32u<<10)|(1u<<16)|(slot<<24)|xhci.event_cycle};
            }
            return;
        }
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
                if(dev==tree_13fe_6300_hs && tree_fault!=NESTED_START) {
                    if(d->control_success==(unsigned)d->retry_full_descriptor) {
                        tree_first_reads++;
                        assert(len==(tree_first_reads==1?8u:18u));
                        if(tree_first_reads==1 && tree_fault!=FULL_TIMEOUT)return;
                        if(tree_fault==PREFIX_ALWAYS)return;
                        if(tree_fault==SLOW_RETRY || tree_fault==DEADLINE_RETRY || tree_fault==FROZEN_RETRY) {
                            tree_wait_at=test_time;
                            tree_waiting=d;
                            native_boundary_clock_hook=tree_late_reply;
                            return;
                        }
                        if(tree_fault==IDENTITY_CHANGE)d->descriptor_buffer[10]^=1;
                        if(tree_fault==BAD_RETRY_PACKET)d->descriptor_buffer[7]=8;
                        if(tree_fault==SHORT_RETRY)cc=13;
                    } else {
                        assert(tree_fault==FULL_TIMEOUT && len==18);
                        return;
                    }
                }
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
                if(tree_fault && d->route_string==2 && port==3) {
                    if(tree_fault==NESTED_START) {
                        assert(!xhci.scanning_boot_roots && tree_slots==4 && xhci.devices[3].boot_media);
                    }
                    if(tree_resets++)assert(tree_disables==1 && freed==4 && !xhci.dcbaa[3]);
                }
                *status|=0x100002|(d->speed==3?0x400:0);
            }
            break;
        case USB_REQ_CLEAR_FEATURE:
            if(feature==USB_FEATURE_PORT_ENABLE) {
                assert(d->route_string==2 && port==3 && *status==0x503 && !tree_port_disables++);
                *status&=~USB_HUB_PORT_ENABLE;
                break;
            }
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
        .status=cc<<24,.control=type|(slot<<24)|xhci.event_cycle};
}

/* Drop the first descriptor behind two high-speed hubs. Model both
 * successful retirement and cases where touching the port is unsafe. */
static void test_usb_tree_retry(void) {
    for(tree_fault=PREFIX_ONCE;tree_fault<=PREFIX_RUNTIME;tree_fault++) {
        stop_fixture();
        static uint64_t dcbaa[16];
        memset(dcbaa,0,sizeof dcbaa);
        xhci.dcbaa=dcbaa;xhci.max_slots=15;xhci.port_count=1;
        tree_defaults=tree_port_disables=0;
        tree_slots=tree_first_reads=tree_disables=tree_resets=0;
        usb_tree_model=true;native_boundary_mmio_hook=tree_doorbell;
        uint32_t state=XHCI_PORTSC_CCS|XHCI_PORTSC_PED|(3u<<10);
        *(uint32_t *)(registers+xhci.op_base+port_offset(0))=xhci.ports[0].portsc=state;
        hotplug_enumerating=tree_fault==PREFIX_RUNTIME;
        assert(enumerate_port(0));
        if(hotplug_enumerating) {
            for(unsigned i=0;i<4;i++)assert(hotplug_hub(&xhci.devices[0],UINT64_MAX));
            for(unsigned i=0;i<4;i++)assert(hotplug_hub(&xhci.devices[1],UINT64_MAX));
        }
        hotplug_enumerating=false;
        assert(tree_first_reads==1 && tree_resets==1 && tree_slots==3);
        bool queued=tree_disables && tree_fault!=DISABLE_LOST;
        assert(xhci.devices[1].boot_retry_ports==(queued?1u<<3:0));
        if(tree_fault==PORT_CHANGE)tree_status[2][3]|=1u<<16;
        if(tree_fault==PARENT_CHANGE)tree_status[1][2]|=1u<<16;
        if(tree_fault==POWER_LOST)tree_status[2][3]&=~USB_HUB_PORT_POWER;
        if(tree_fault==DISCONNECTED)tree_status[2][3]=USB_HUB_PORT_POWER;
        /* Exercise record reuse between scans, including a live sibling
         * disk. The deferred operation must allocate a different record. */
        bool sibling=tree_fault==PREFIX_ONCE;
        if(sibling) {
            xhci.port_count=2;
            *(uint32_t *)(registers+xhci.op_base+port_offset(1))=xhci.ports[1].portsc=state;
            assert(enumerate_port(1) && tree_slots==6 && xhci.devices[4].boot_media);
        }
        bool timed=tree_fault==SLOW_RETRY || tree_fault==DEADLINE_RETRY || tree_fault==FROZEN_RETRY;
        if(timed) {
            test_time=1000;
            test_time_step=tree_fault==FROZEN_RETRY?0:100000;
            rtl_test_clock=true;
        }
        retry_boot_hub_ports();
        retry_boot_hub_ports();
        if(timed) {
            assert(xhci.boot_descriptor_deadline==tree_wait_at+test_time_step+5000000);
            if(tree_fault==SLOW_RETRY)assert(!tree_waiting && test_time<xhci.boot_descriptor_deadline);
            if(tree_fault==DEADLINE_RETRY)assert(tree_waiting && test_time>=xhci.boot_descriptor_deadline &&
                test_time<=xhci.boot_descriptor_deadline+test_time_step);
            if(tree_fault==FROZEN_RETRY)assert(tree_waiting && test_time==tree_wait_at);
            tree_waiting=NULL;native_boundary_clock_hook=NULL;
            test_time_step=1000;rtl_test_clock=false;
        } else assert(!xhci.boot_descriptor_deadline);
        assert(!xhci.devices[1].boot_retry_ports);
        if(tree_fault==DEFAULT_SHORT || tree_fault==DEFAULT_TIMEOUT || tree_fault==DEFAULT_CHANGE) {
            assert(tree_defaults==1 && tree_slots==4 && tree_disables==2 && freed==8 && !dcbaa[4]);
            assert(tree_first_reads==1 && tree_resets==2 && tree_port_disables==(tree_fault!=DEFAULT_CHANGE));
            assert(!xhci.devices[2].present && xhci.addressed_devices==2 && xhci.routed_devices==1);
            usb_tree_model=false;native_boundary_mmio_hook=NULL;
            continue;
        }
        bool retried=tree_fault==IDENTITY_CHANGE || timed || tree_fault==PREFIX_ONCE || tree_fault==PREFIX_ALWAYS ||
                     tree_fault==BAD_RETRY_PACKET || tree_fault==SHORT_RETRY;
        bool disabled=retried || tree_fault==PORT_CHANGE || tree_fault==PARENT_CHANGE ||
                      tree_fault==POWER_LOST || tree_fault==DISCONNECTED;
        unsigned extra=sibling?3:0;
        assert(tree_first_reads==1u+retried && tree_defaults==retried && tree_resets==tree_first_reads+retried && tree_slots==2+tree_first_reads+extra);
        assert(tree_disables==(unsigned)(disabled || tree_fault==DISABLE_LOST) && freed==(disabled?4u:0u));
        assert(xhci.addressed_devices==tree_slots-disabled && xhci.routed_devices==xhci.addressed_devices-1-sibling);
        assert(xhci.hubs_seen==2u+2*sibling && xhci.configured_devices==2u+extra+sibling+(tree_fault==SLOW_RETRY));
        struct xhci_device *d=&xhci.devices[2+extra];
        if(sibling) {
            assert(d->boot_media && d->slot_id==7 && d->product_id==0x6300 && d->ep0_max_packet==64);
            assert(xhci.devices[4].boot_media && xhci.devices[4].product_id==0x6700);
        }
        else if(tree_fault==SLOW_RETRY)assert(d->boot_media && d->product_id==0x6300);
        else if(tree_fault==BAD_RETRY_PACKET || tree_fault==IDENTITY_CHANGE)assert(!d->configured && !d->boot_media && d->control_success==2);
        else if(tree_fault==SHORT_RETRY)assert(d->control_failed && !d->boot_media && d->control_completion==13);
        else if(disabled && !retried)assert(!d->present && !dcbaa[3]);
        else assert(d->control_pending && d->control_failed && dcbaa[d->slot_id] && !d->boot_media);
        if(tree_fault==DISABLE_LOST)assert(xhci.command_failed && d->removed && !d->slot_disabled);
        usb_tree_model=false;native_boundary_mmio_hook=NULL;
    }
    tree_fault=TREE_OK;
    puts("xhci-usb-tree: PASS deferred HS retry, address-zero read, port and identity checks, late completion, deadline, stalled clock, sibling reuse, path changes, disconnect, malformed and short replies, lost disable and runtime exclusion");
}

/* A still-present replacement of the parent must cancel the queued
 * scan. A stable hub sees its first child reset after the other root. */
static void test_nested_boot_scan(void) {
    for(tree_fault=NESTED_START;tree_fault<=NESTED_CHANGE;tree_fault++) {
        stop_fixture();
        static uint64_t dcbaa[16];
        memset(dcbaa,0,sizeof dcbaa);
        xhci.dcbaa=dcbaa;xhci.max_slots=15;xhci.port_count=2;
        tree_slots=tree_depths=tree_resets=tree_disables=0;
        usb_tree_model=true;native_boundary_mmio_hook=tree_doorbell;
        for(unsigned p=0;p<2;p++) {
            uint32_t state=XHCI_PORTSC_CCS|XHCI_PORTSC_PED|(3u<<10);
            *(uint32_t *)(registers+xhci.op_base+port_offset(p))=xhci.ports[p].portsc=state;
        }
        /* The second root has a hub with a direct workspace disk. */
        if(tree_fault==NESTED_START) {
            enumerate_boot_tree();
            assert(tree_slots==5 && tree_resets==1 && xhci.devices[4].boot_media &&
                   xhci.devices[4].product_id==0x6300 && !tree_disables);
            scan_nested_boot_hubs();
            assert(tree_slots==5 && tree_resets==1);
        } else {
            xhci.scanning_boot_roots=true;
            assert(enumerate_port(0) && tree_slots==2 && xhci.devices[1].boot_scan_pending);
            xhci.scanning_boot_roots=false;
            tree_status[1][2]|=1u<<16;
            scan_nested_boot_hubs();
            assert(xhci.devices[1].removed && !tree_resets && tree_slots==2);
        }
        assert(!xhci.scanning_boot_roots && !xhci.devices[1].boot_scan_pending);
        usb_tree_model=false;native_boundary_mmio_hook=NULL;
    }
    tree_fault=TREE_OK;
    puts("xhci-usb-tree: PASS nested first reset after sibling media, cancelled on upstream replacement");
}

/* The hub reports a connection long after startup, without a change
 * latch. Exercise the asynchronous GET_STATUS and the normal worker. */
static void test_late_nested_connection(void) {
    stop_fixture();
    static uint64_t dcbaa[16];
    memset(dcbaa,0,sizeof dcbaa);
    xhci.dcbaa=dcbaa;xhci.max_slots=15;xhci.port_count=2;
    tree_slots=tree_depths=tree_resets=tree_disables=0;
    tree_fault=NESTED_START;
    usb_tree_model=true;native_boundary_mmio_hook=tree_doorbell;
    xhci.scanning_boot_roots=true;
    for(unsigned p=0;p<2;p++) {
        uint32_t state=XHCI_PORTSC_CCS|XHCI_PORTSC_PED|(3u<<10);
        *(uint32_t *)(registers+xhci.op_base+port_offset(p))=xhci.ports[p].portsc=state;
        assert(enumerate_port(p));
    }
    xhci.scanning_boot_roots=false;
    tree_status[2][3]=USB_HUB_PORT_POWER;
    scan_nested_boot_hubs();
    struct xhci_device *hub=&xhci.devices[1];
    assert(tree_slots==4 && !tree_resets && hub->route_string==2);
    hotplug_enabled=true;
    test_time_step=0;
    test_time=3600000000ull;
    /* A transient connection must not cause a reset once gone. */
    apply_hub_port_status(hub,3,USB_HUB_PORT_CONNECTION);
    apply_hub_port_status(hub,3,USB_HUB_PORT_POWER|USB_HUB_PORT_CONNECTION|USB_HUB_PORT_RESET);
    apply_hub_port_status(hub,3,USB_HUB_PORT_POWER|USB_HUB_PORT_CONNECTION|USB_HUB_PORT_OVERCURRENT);
    assert(!hub->hub_insertions);
    apply_hub_port_status(hub,3,USB_HUB_PORT_POWER|USB_HUB_PORT_CONNECTION);
    assert(hub->hub_insertions==(1u<<3));
    apply_hub_port_status(hub,3,USB_HUB_PORT_POWER);
    assert(!hub->hub_insertions);
    test_time+=86400000000ull;
    tree_status[2][3]=USB_HUB_PORT_POWER|USB_HUB_PORT_CONNECTION;
    xhci.hub_poll_cursor=1;hub->hub_poll_port=3;
    service_hub_changes();
    assert(hub->hub_status_pending);
    struct xhci_trb event;
    assert(poll_event(&event));dispatch_transfer_event(&event);
    assert(hub->hub_insertions==(1u<<3));
    uint64_t due=hub->hub_insert_after;
    assert(!hotplug_hub(hub,due-1));
    test_time=due+60000000;
    apply_hub_port_status(hub,3,tree_status[2][3]);
    assert(hotplug_hub(hub,test_time));
    assert(tree_resets==1 && tree_slots==5 && xhci.devices[4].media_pending &&
           xhci.devices[4].product_id==0x6300 && !xhci.devices[3].removed);
    apply_hub_port_status(hub,3,tree_status[2][3]);
    assert(!hub->hub_insertions && !hotplug_hub(hub,UINT64_MAX));
    hotplug_enabled=false;test_time_step=1000;
    tree_fault=TREE_OK;usb_tree_model=false;native_boundary_mmio_hook=NULL;
    puts("xhci-usb-tree: PASS late nested connection without change flag, bounce and single admission");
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
        if(runtime)assert(enumerate_port(p));
    }
    if(!runtime)enumerate_boot_tree();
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
    test_usb_tree_retry();
    test_nested_boot_scan();
    test_late_nested_connection();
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
