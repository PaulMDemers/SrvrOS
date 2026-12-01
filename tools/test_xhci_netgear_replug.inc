/* Run the real desktop owner, hub port reset, Enable/Address Slot, descriptor
 * checks, firmware loader and encrypted transport against modeled USB and AP.
 * Deliberately return the old slot number for the replacement. */
static uint64_t bu_test_dcbaa[8],bu_test_old_owner;
static uint64_t bu_test_old_rx;
static uint32_t bu_test_port;
static unsigned bu_test_replug_phase,bu_test_resets,bu_test_disables;
static const uint8_t bu_test_config[]={
    9,2,53,0,1,1,0,0x80,250,9,4,0,0,5,0xff,0xff,0xff,2,
    7,5,0x84,2,0,2,0,7,5,5,2,0,2,0,7,5,6,2,0,2,0,7,5,0x87,3,64,0,3,7,5,8,2,0,2,0,
};

static void bu_test_replug_mmio(uint64_t offset,uint32_t value) {
    struct xhci_device *old=&xhci.devices[3],*next=bu_desktop.replacement;
    if(offset==xhci.db_base && !value) {
        unsigned n=(xhci.command_enqueue+XHCI_TRB_COUNT-2)%(XHCI_TRB_COUNT-1);
        const struct xhci_trb *cmd=&xhci.command_ring[n];
        unsigned op=(cmd->control>>10)&63;
        if(op==XHCI_TRB_TYPE_DISABLE_SLOT || op==XHCI_TRB_TYPE_ENABLE_SLOT ||
           op==XHCI_TRB_TYPE_ADDRESS_DEVICE) {
            if(op==XHCI_TRB_TYPE_DISABLE_SLOT) {
                assert(cmd->control>>24==4 && !bu_rx_owner && !bu_desktop.worker &&
                       !bu_ip.live && !bu_ip.rx && net_device_selected_is(&bu_ip.ops));
                assert(bu_test_disables++<2);
            } else {
                assert(old->slot_disabled && bu_test_resets==1 && next && next!=old &&
                       next->ep0_ring_phys!=old->ep0_ring_phys && next->route_string==4 &&
                       next->parent_slot_id==1 && next->speed==3);
                if(op==XHCI_TRB_TYPE_ENABLE_SLOT)assert(!xhci.dcbaa[4]);
                else assert(xhci.dcbaa[4]==next->output_context_phys);
            }
            uint64_t ptr=xhci.command_ring_phys+n*16;
            xhci.event_ring[xhci.event_dequeue]=(struct xhci_trb){
                .parameter_low=(uint32_t)ptr,.parameter_high=ptr>>32,.status=1u<<24,
                .control=(33u<<10)|(4u<<24)|xhci.event_cycle
            };
            return;
        }
    }
    if(offset==xhci.db_base+4 && value==1) {
        struct xhci_device *hub=&xhci.devices[0];
        const struct xhci_trb *setup=(const void *)(uintptr_t)hub->control_td[0];
        unsigned req=(setup->parameter_low>>8)&255,feature=setup->parameter_low>>16;
        assert((setup->parameter_high&0xffff)==4);
        if(req==USB_REQ_GET_STATUS) {
            assert((setup->parameter_low&255)==0xa3);
            for(unsigned i=0;i<4;i++)hub->descriptor_buffer[i]=bu_test_port>>(i*8);
        } else if(req==USB_REQ_SET_FEATURE) {
            assert(old->slot_disabled && feature==USB_FEATURE_PORT_RESET && bu_test_resets++==0);
            bu_test_port=0x503|(1u<<USB_FEATURE_C_PORT_RESET);
        } else {
            assert(req==USB_REQ_CLEAR_FEATURE && (feature==USB_FEATURE_C_PORT_CONNECTION ||
                   feature==USB_FEATURE_C_PORT_RESET));
            bu_test_port&=~(1u<<feature);
        }
        rtl_firmware_completion(hub->control_td[hub->control_td_count-1],1,1,0);
        return;
    }
    if(next && !next->rtl8822bu_identified && offset==xhci.db_base+16 && value==1) {
        bool vendor=strict_control.device==next;
        const struct xhci_trb *setup=(const void *)(uintptr_t)(vendor?strict_control.setup:next->control_td[0]);
        unsigned req=(setup->parameter_low>>8)&255,kind=setup->parameter_low>>24;
        unsigned length=setup->parameter_high>>16;
        if(vendor) {
            assert(req==5 && length==4);
            memcpy(next->descriptor_buffer,(const uint8_t[]){0x35,0x3d,0x49,12},4);
        } else if(req==USB_REQ_GET_DESCRIPTOR && kind==USB_DESC_DEVICE) {
            uint8_t descriptor[]={18,1,0,2,0,0,0,64,0x46,0x08,0x55,0x90,0x10,2,0,0,0,1};
            assert(length==8 || length==18);
            if(bu_test_replug_case==2)descriptor[10]^=1;
            memcpy(next->descriptor_buffer,descriptor,length);
        } else if(req==USB_REQ_GET_DESCRIPTOR) {
            assert(kind==USB_DESC_CONFIGURATION && length<=sizeof bu_test_config);
            memcpy(next->descriptor_buffer,bu_test_config,length);
        } else assert(req==USB_REQ_SET_CONFIGURATION && !length);
        uint64_t ptr=vendor?strict_control.status:next->control_td[next->control_td_count-1];
        rtl_firmware_completion(ptr,4,1,0);
        return;
    }
    bu_model_mmio(offset,value);
}

static bool bu_test_replug_begin(const struct srv_wifi_snapshot *view) {
    bu_test_old_owner=view->owner;
    struct xhci_device *old=&xhci.devices[3];
    xhci.max_slots=7;xhci.dcbaa=bu_test_dcbaa;
    bu_test_dcbaa[4]=old->output_context_phys;
    struct srv_wifi_select request=rtl_test_desktop_request(view,0);
    assert(wifi_service_request(SRV_WIFI_CONNECT,&request)==SRV_WIFI_OK);
    return true;
}

static bool bu_test_replug_running(void) {
    struct srv_wifi_snapshot view;
    int status=wifi_service_snapshot(0,&view);
    struct xhci_device *old=&xhci.devices[3];
    if(!bu_test_replug_phase && status==SRV_WIFI_OK && (view.flags&SRV_WIFI_CONNECTED)) {
        struct srv_wifi_select request=rtl_test_desktop_request(&view,SRV_WIFI_NONE);
        assert(wifi_service_request(SRV_WIFI_DISCONNECT,&request)==SRV_WIFI_OK);
        bu_test_replug_phase=1;
    } else if(bu_test_replug_phase==1 && status==SRV_WIFI_OK && (view.flags&SRV_WIFI_CLOSED)) {
        assert(!bu_rx_owner && bu_desktop.registered && !bu_ip.rx && bu_model.rx_stops==1 &&
               bu_model.stop==1 && bu_model.eapol_stop==1 && !old->rtl8822bu_firmware_active);
        if(bu_test_replug_case==3)return false;
        bu_test_old_rx=bu_model.rx_ring;
        bu_test_port=0x100|(1u<<USB_FEATURE_C_PORT_CONNECTION);
        native_boundary_mmio_hook=bu_test_replug_mmio;
        bu_test_replug_phase=2;
    } else if(bu_test_replug_phase==2 && old->slot_disabled) {
        assert(wifi_service_snapshot(bu_test_old_owner,&view)==SRV_WIFI_STALE);
        assert(!freed && !xhci.dcbaa[4] && !xhci.devices[1].removed && !xhci.devices[2].removed);
        bu_test_port|=USB_HUB_PORT_CONNECTION;
        port_model.active=port_model.connected=true;
        port_model.state=XHCI_PORTSC_CCS|XHCI_PORTSC_PED;
        const uint8_t *image=bu_model.image,*phy=bu_model.phy;
        bu_model_reset(image,phy,BU_STA_IP);
        bu_model.cut=BU_STATION_IP;
        memset(&ap,0,sizeof ap);
        assert(stack5_peer_generation(1));
        bu_test_replug_phase=3;
    } else if(bu_test_replug_phase==3 && status==SRV_WIFI_OK && view.owner && view.owner!=bu_test_old_owner) {
        assert(view.generation==2 && (view.flags&SRV_WIFI_READY) && bu_model.rx_ring!=bu_test_old_rx);
        struct srv_device_info device;
        assert(old->wifi_replaced && xhci_device_snapshot(3,&device)==5 &&
               device.vendor_id==0x0846 && device.product_id==0x9055 && (device.flags&SRV_DEVICE_WIFI));
        struct srv_wifi_select request=rtl_test_desktop_request(&view,0);
        assert(wifi_service_request(SRV_WIFI_CONNECT,&request)==SRV_WIFI_OK);
        bu_test_replug_phase=4;
    } else if(!bu_test_replug_check && bu_test_replug_phase==4 && (view.flags&SRV_WIFI_CONNECTED)) {
        struct srv_net_status_info net;
        uint32_t address=0;
        assert(net_status_info(&net)==0 && net.dhcp_configured && net.worker_started);
        assert(net_ping(net.router_ip,1,100,NULL)==0 && net_dns_resolve("example.com",&address)==0 && address);
        int64_t connection=net_connect(address,80,true);
        assert(connection>0);
        for(unsigned i=0;i<100 && net_error(connection)==SRV_NETERR_INPROGRESS;i++)
            scheduler_wait_timeout(NULL,NULL,NULL,0);
        assert(net_error(connection)==SRV_NETERR_NONE);
        static const char request[]="GET / HTTP/1.0\r\nHost: example.com\r\nConnection: close\r\n\r\n";
        assert(net_respond(connection,request,sizeof request-1,true)==sizeof request-1);
        char response[128];
        size_t bytes=0;
        bool eof=false;
        for(unsigned i=0;i<100;i++) {
            int64_t n=net_read(connection,response+bytes,sizeof response-bytes,true);
            if(n==SRV_ERR_AGAIN){scheduler_wait_timeout(NULL,NULL,NULL,0);continue;}
            assert(n>=0 && (size_t)n<sizeof response-bytes);
            if(!n){eof=true;break;}
            bytes+=(size_t)n;
        }
        assert(eof && bytes>17 && !memcmp(response,"HTTP/1.1 200 OK",15) && !memcmp(response+bytes-2,"OK",2));
        assert(net_close(connection)==0);
        for(unsigned i=0;i<250;i++) {
            assert(net_status_info(&net)==0);
            if(!net.tcp_connection_count)break;
            scheduler_wait_timeout(NULL,NULL,NULL,0);
        }
        assert(!net.tcp_connection_count && ap.closed && ap.dns==1 && ap.icmp==1);
        struct srv_wifi_select disconnect=rtl_test_desktop_request(&view,SRV_WIFI_NONE);
        assert(wifi_service_request(SRV_WIFI_DISCONNECT,&disconnect)==SRV_WIFI_OK);
        bu_test_replug_phase=5;
    }
    return bu_desktop.disconnected<2;
}

static void bu_test_replug_assert(bool safe) {
    assert(safe && !bu_rx_owner && !net_device_selected_is(&bu_ip.ops) && !bu_desktop.owner &&
           !xhci.devices[1].removed && !xhci.devices[2].removed && !freed);
    if(bu_test_replug_case==1) {
        assert(bu_test_replug_phase==5 && bu_desktop.connected==2 && bu_desktop.disconnected==2 &&
               bu_test_disables==1 && bu_desktop.replacement==device_by_slot(4) &&
               bu_desktop.replacement->rtl8822bu_firmware_attempted && bu_model.ddma==40 &&
               bu_model.stop==1 && bu_model.rx_stops==1);
    } else {
        assert(bu_desktop.connected==1 && bu_desktop.disconnected==1);
        if(bu_test_replug_case==2)
            assert(bu_test_disables==2 && !device_by_slot(4) && !bu_desktop.replacement->rtl8822bu_firmware_attempted);
        else assert(!bu_test_disables && !bu_desktop.replacement);
    }
}
