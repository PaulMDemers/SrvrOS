/* The boot diagnostic owns the station, xHCI polling and network provider
 * on CPU 0. The provider copies Ethernet TX and services asynchronous DMA. */
#include <srvros/packet_observation.h>

enum {
    BU_IP_QUEUE=4, BU_IP_TX_LIMIT=48, BU_IP_POLLS=200000,
    BU_IP_TIMEOUT_US=12000000, BU_IP_OUT_US=250000,
};

enum bu_ip_packet { BU_IP_OTHER, BU_IP_ARP_REQUEST, BU_IP_ARP_REPLY, BU_IP_DNS, BU_IP_HTTP, BU_IP_PACKET_COUNT };
enum bu_dhcp_rx_window { BU_DHCP_OFFER, BU_DHCP_ACK, BU_DHCP_LATE, BU_DHCP_WINDOWS };
enum bu_dhcp_mac_phase { BU_MAC_REQUEST, BU_MAC_VERDICT, BU_MAC_LATE, BU_MAC_PHASES };

static const uint8_t bu_dhcp_mac_selectors[]={0x30,0x00,0x60,0xa0};
struct bu_dhcp_mac_sample {
    struct bu_mac_report report;
    uint16_t counters[sizeof bu_dhcp_mac_selectors];
    uint32_t queue,status,pointer;
    unsigned dma_valid,posted_before,completed_before,posted,completed,consumed,state;
    uint64_t start_us,end_us,dequeue;
    bool attempted;
};

static struct {
    struct bu_upload *up;
    struct bu_rx *rx;
    struct net_device_ops ops;
    struct net_bounded_probe probe;
    struct net_bounded_probe_io io;
    struct { uint16_t size; uint8_t frame[RTL_CU_ETH_MAX]; } queue[BU_IP_QUEUE];
    uint8_t plain[WPA2_CCMP_DATA_MAX],ethernet[RTL_CU_ETH_MAX];
    struct { unsigned enqueued,posted,completed,received; } traffic[BU_IP_PACKET_COUNT];
    struct bu_dhcp_rx_trace dhcp_rx[BU_DHCP_WINDOWS];
    struct bu_dhcp_mac_sample dhcp_mac[BU_MAC_PHASES];
    enum bu_ip_packet in_flight;
    unsigned head,queued,posted,completed,protected_rx,received,http;
    unsigned syn_ordinal,syn_depth;
    unsigned discover_ordinal,request_ordinal,request_retry_ordinal,arp_ordinal,dns_ordinal;
    unsigned ack_waiting,ack_late,ack_wrong_xid;
    unsigned dhcp_rx_completed;
    uint32_t discover_xid,request_xid,request_retry_xid;
    uint64_t first_ack_us;
    uint64_t deadline,tx_started,generation;
    bool live,accepting,failed,opened,dhcp,dns,finished,drained,retired,desktop,late_window;
} bu_ip;

static unsigned bu_ip_be16(const uint8_t *p) {
    return (unsigned)p[0]<<8 | p[1];
}

/* Called only for a DHCP envelope validated by packet_observe. */
static uint32_t bu_ip_dhcp_xid(const uint8_t *frame) {
    const uint8_t *xid=frame+26+4*(frame[14]&15u);
    return (uint32_t)bu_ip_be16(xid)<<16|bu_ip_be16(xid+2);
}

/* Classify the Ethernet envelope for the receipt, independent of stack admission. */
static enum bu_ip_packet bu_ip_classify(const uint8_t *frame,size_t size,bool received) {
    if(size<14)return BU_IP_OTHER;
    unsigned type=bu_ip_be16(frame+12);
    if(type==0x0806 && size>=42 && frame[18]==6 && frame[19]==4) {
        unsigned opcode=bu_ip_be16(frame+20);
        if(opcode==1)return BU_IP_ARP_REQUEST;
        if(opcode==2)return BU_IP_ARP_REPLY;
    }
    if(type!=0x0800 || size<34 || frame[14]>>4!=4 || (bu_ip_be16(frame+20)&0x3fff))return BU_IP_OTHER;
    unsigned header=(frame[14]&15u)*4, length=bu_ip_be16(frame+16);
    if(header<20 || length<header+4 || length>size-14)return BU_IP_OTHER;
    unsigned port=bu_ip_be16(frame+14+header+(received?0:2));
    if(frame[23]==17 && length>=header+8 && port==53)return BU_IP_DNS;
    if(frame[23]==6 && length>=header+20 && port==80)return BU_IP_HTTP;
    return BU_IP_OTHER;
}

static bool bu_ip_current(void *context,uint64_t epoch) {
    if(context!=&bu_ip || !bu_ip.live || bu_ip.failed || epoch!=bu_ip.generation)return false;
    const struct bu_rx *rx=bu_ip.rx;
    return bu_rx_owner==rx && !rx->failed && !device_removed(rx->device) &&
        wifi_hub_path_present(rx->device) && rx->station->keys.phase==WPA2_CCMP_ACTIVE &&
        rx->station->keys.generation==epoch;
}

static bool bu_ip_link(void *context,struct net_device_link *link) {
    link->up=bu_ip_current(context,bu_ip.generation);
    return true;
}

static bool bu_ip_send(void *context,const uint8_t *frame,uint16_t size) {
    uint64_t flags=event_irq_save();
    bool ready=bu_ip.accepting && bu_ip_current(context,bu_ip.generation) &&
        size>=14 && size<=RTL_CU_ETH_MAX && bu_ip.queued<BU_IP_QUEUE &&
        (bu_ip.desktop || bu_ip.posted+bu_ip.queued<BU_IP_TX_LIMIT);
    if(ready) {
        unsigned tail=(bu_ip.head+bu_ip.queued)%BU_IP_QUEUE;
        bu_ip.queue[tail].size=size;
        copy_bytes(bu_ip.queue[tail].frame,frame,size);
        bu_ip.queued++;
        bu_ip.traffic[bu_ip_classify(frame,size,false)].enqueued++;
    }
    event_irq_restore(flags);
    return ready;
}

static void bu_ip_sample_mac(struct bu_rx *rx,enum bu_dhcp_mac_phase phase) {
    struct bu_dhcp_mac_sample *s=&bu_ip.dhcp_mac[phase];
    struct xhci_device *d=rx->device;
    if(s->attempted || !bu_ip_current(&bu_ip,bu_ip.generation) || d->control_pending ||
       d->control_failed || d->ep0_quarantined)return;
    for(unsigned i=0;i<phase;i++) {
        const struct bu_mac_report *previous=&bu_ip.dhcp_mac[i].report;
        if(previous->selected && !previous->restored)return;
    }
    s->attempted=true;
    s->start_us=timer_monotonic_us();
    s->posted_before=rx->posted;s->completed_before=rx->completed;
    /* RTL8822B RXERR reports: CCK, OFDM, HT good MPDUs and RX-full drops.
     * The counts cover all matching MAC activity, without identifying XID. */
    bu_rx_mac_report(d,bu_dhcp_mac_selectors,sizeof bu_dhcp_mac_selectors,s->counters,&s->report);
    if(bu_read(d,0x284,4,&s->queue))s->dma_valid|=1; /* RXPKT_NUM */
    if(bu_read(d,0x288,4,&s->status))s->dma_valid|=2; /* RXDMA_STATUS */
    if(bu_read(d,0x28c,4,&s->pointer))s->dma_valid|=4; /* RXDMA_DPR */
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    s->state=context_read32(d->output_context,BU_RX_DCI,0)&7;
    s->dequeue=bu_rx_cursor(rx);
    s->posted=rx->posted;s->completed=rx->completed;s->consumed=rx->consumed;
    s->end_us=timer_monotonic_us();
}

static bool bu_ip_tx(void) {
    struct bu_upload *up=bu_ip.up;
    struct bu_rx *rx=bu_ip.rx;
    struct xhci_device *d=rx->device;
    if(d->bulk_pending)return timer_monotonic_us()-bu_ip.tx_started<BU_IP_OUT_US;
    if(bu_ip.completed!=bu_ip.posted) {
        if(bu_ip.posted==bu_ip.discover_ordinal)
            bu_record_tx_completion(&rx->station->discover_tx,d,BU_EAPOL_DCI);
        if(bu_ip.posted==bu_ip.request_ordinal)
            bu_record_tx_completion(&rx->station->request_tx,d,BU_EAPOL_DCI);
        if(bu_ip.posted==bu_ip.request_retry_ordinal)
            bu_record_tx_completion(&rx->station->request_retry_tx,d,BU_EAPOL_DCI);
        if(bu_ip.posted==bu_ip.arp_ordinal)
            bu_record_tx_completion(&rx->station->arp_tx,d,BU_EAPOL_DCI);
        if(bu_ip.posted==bu_ip.dns_ordinal)
            bu_record_tx_completion(&rx->station->dns_tx,d,BU_EAPOL_DCI);
        if(bu_ip.posted==bu_ip.syn_ordinal)
            bu_record_tx_completion(&rx->station->syn_tx,d,BU_EAPOL_DCI);
        if(!d->bulk_done || d->bulk_dci!=BU_EAPOL_DCI || d->bulk_completion!=1 || d->bulk_remaining)
            return false;
        bu_ip.completed++;
        bu_ip.traffic[bu_ip.in_flight].completed++;
        if(bu_ip.completed==1)
            console_printf("rtl8822bu-ip-first-out: dci=%u cc=%u residue=%u\n",
                (uint64_t)d->bulk_dci,(uint64_t)d->bulk_completion,(uint64_t)d->bulk_remaining);
    }
    if(!bu_ip.queued || rx->posted-rx->completed<BU_RX_DEPTH)return true;

    unsigned head=bu_ip.head,size=bu_ip.queue[head].size;
    const uint8_t *ethernet=bu_ip.queue[head].frame;
    enum bu_ip_packet kind=bu_ip_classify(ethernet,size,false);
    /* Classification has verified the IPv4 and TCP header lengths. */
    bool syn=kind==BU_IP_HTTP && !bu_ip.syn_ordinal && ethernet[27+4*(ethernet[14]&15u)]==2;
    bool discover=false,request=false,retry=false;
    if(bu_ip.desktop && !bu_ip.probe.closed &&
       (!bu_ip.discover_ordinal || !bu_ip.request_retry_ordinal)) {
        struct packet_observation observation=packet_observe(ethernet,size);
        discover=!bu_ip.discover_ordinal && observation.role==4 && observation.message==1;
        request=observation.role==4 && observation.message==3;
        retry=request && bu_ip.request_ordinal;
        if(retry && bu_ip_dhcp_xid(ethernet)!=bu_ip.request_xid)return false;
        const struct net_dhcp_observation *dhcp=&bu_ip.probe.dhcp_observation;
        if(retry && (dhcp->finished || dhcp->accepted_ack || dhcp->end_reason==NET_DHCP_NAK)) {
            rtl_cu_erase(&bu_ip.queue[head],sizeof bu_ip.queue[head]);
            bu_ip.head=(head+1)%BU_IP_QUEUE;
            bu_ip.queued--;
            return true;
        }
    }
    if(request && !retry) {
        bu_ip_sample_mac(rx,BU_MAC_REQUEST);
        if(!bu_ip_current(&bu_ip,bu_ip.generation) || d->control_failed || d->ep0_quarantined)return false;
        /* EP0 can dispatch bulk IN. Let the normal consumer refill before
         * submitting a Request if a receive completed during the sample. */
        if(rx->posted-rx->completed<BU_RX_DEPTH)return true;
    }
    bool arp=bu_ip.desktop && kind==BU_IP_ARP_REQUEST && !bu_ip.arp_ordinal;
    bool dns=bu_ip.desktop && kind==BU_IP_DNS && !bu_ip.dns_ordinal;
    /* The offset skips eight padding bytes when the USB size would otherwise
     * need a zero-length packet. CCMP owns the IV and MIC in the MPDU. */
    unsigned offset=BU_DESC_BYTES+((BU_DESC_BYTES+size+34)%512==0?8:0);
    uint8_t *packet=up->packet;
    zero_bytes(packet,offset);
    unsigned sequence=++rx->station->sequence;
    size_t mpdu=rtl_cu_data_seal(&rx->station->keys,bu_ip.generation,ethernet,
        size,sequence,bu_ip.plain,packet+offset,PMM_FRAME_SIZE-offset);
    if(!mpdu)return false;
    packet[0]=(uint8_t)mpdu;packet[1]=(uint8_t)(mpdu>>8);
    packet[2]=(uint8_t)offset;packet[3]=4; /* Last segment. */
    packet[5]=7;packet[6]=8;packet[13]=5; /* Same pipe and fixed legacy rate as EAPOL. */
    if(syn || discover || request || arp || dns) {
        packet[10]=1u<<3; /* SPE_RPT. */
        packet[24]=syn && !bu_ip.desktop?BU_STA_SYN_TAG:
            bu_station_data_tag(rx->station)+(retry?24:syn?20:discover?4:request?8:arp?12:16);
    }
    packet[36]=(uint8_t)(sequence<<4);packet[37]=(uint8_t)(sequence>>4);
    unsigned checksum=0;
    for(unsigned i=0;i<32;i+=2)checksum^=packet[i]|(unsigned)packet[i+1]<<8;
    packet[28]=(uint8_t)checksum;packet[29]=(uint8_t)(checksum>>8);
    if(!bu_submit_out(up,&up->eapol,(unsigned)(offset+mpdu),true))return false;
    if(syn || discover || request || arp || dns) {
        unsigned *ordinal=retry?&bu_ip.request_retry_ordinal:syn?&bu_ip.syn_ordinal:
            discover?&bu_ip.discover_ordinal:request?&bu_ip.request_ordinal:
            arp?&bu_ip.arp_ordinal:&bu_ip.dns_ordinal;
        struct bu_station *sta=rx->station;
        struct bu_tx_observation *trace=retry?&sta->request_retry_tx:syn?&sta->syn_tx:
            discover?&sta->discover_tx:request?&sta->request_tx:
            arp?&sta->arp_tx:&sta->dns_tx;
        if(discover)bu_ip.discover_xid=bu_ip_dhcp_xid(ethernet);
        if(retry)bu_ip.request_retry_xid=bu_ip_dhcp_xid(ethernet);
        else if(request)bu_ip.request_xid=bu_ip_dhcp_xid(ethernet);
        *ordinal=bu_ip.posted+1;
        *trace=(struct bu_tx_observation){.tag=packet[24],
            .depth=rx->posted-rx->completed,.submitted_us=timer_monotonic_us(),.radio.active=true};
        if(syn)bu_ip.syn_depth=trace->depth;
    }
    bu_ip.in_flight=kind;
    bu_ip.traffic[bu_ip.in_flight].posted++;
    if(!bu_ip.posted)console_printf("rtl8822bu-ip-first-submit: dci=%u rx_pending=%u bytes=%u\n",
        (uint64_t)BU_EAPOL_DCI,(uint64_t)(rx->posted-rx->completed),(uint64_t)(offset+mpdu));
    rtl_cu_erase(&bu_ip.queue[head],sizeof bu_ip.queue[head]);
    bu_ip.head=(head+1)%BU_IP_QUEUE;
    bu_ip.queued--;
    bu_ip.posted++;
    bu_ip.tx_started=timer_monotonic_us();
    return true;
}

static void bu_ip_dispatch(void) {
    for(unsigned i=0;i<32;i++) {
        struct xhci_trb event;
        if(!poll_event(&event))break;
        dispatch_transfer_event(&event);
    }
}

static void bu_ip_observe_ack(const uint8_t *frame,size_t length,bool deliver) {
    if(!bu_ip.desktop || !bu_ip.request_ordinal || (bu_ip.probe.dhcp_observation.finished && deliver))return;
    struct packet_observation observation=packet_observe(frame,length);
    if(observation.role!=5 || observation.message!=5)return;
    if(bu_ip_dhcp_xid(frame)!=bu_ip.request_xid) {
        bu_ip.ack_wrong_xid++;
        return;
    }
    if(!bu_ip.ack_waiting && !bu_ip.ack_late)bu_ip.first_ack_us=timer_monotonic_us();
    if(deliver)bu_ip.ack_waiting++;
    else bu_ip.ack_late++;
}

static uint64_t bu_ip_receive(struct bu_rx *rx,uint64_t budget,bool deliver) {
    struct bu_dhcp_rx_trace *trace=NULL;
    if(bu_ip.desktop && budget && (!deliver || !bu_ip.probe.dhcp_observation.finished)) {
        enum bu_dhcp_rx_window window=!deliver?BU_DHCP_LATE:bu_ip.request_ordinal?BU_DHCP_ACK:BU_DHCP_OFFER;
        trace=&bu_ip.dhcp_rx[window];
        trace->completions+=rx->completed-bu_ip.dhcp_rx_completed;
        bu_ip.dhcp_rx_completed=rx->completed;
    }
    rx->dhcp_trace=trace;
    uint64_t received=0;
    for(unsigned i=0;received<budget && i<32;i++) {
        const uint8_t *frame;
        size_t size;
        if(!bu_station_next_frame(rx,&frame,&size))break;
        if(size<2 || !(frame[1]&0x40))continue;
        bu_ip.protected_rx++;
        bool authenticated;
        size_t length=rtl_cu_data_rx_observe(&rx->station->keys,bu_ip.generation,
            frame,size,bu_ip.plain,bu_ip.ethernet,&authenticated);
        if(trace && bu_station_ap_data(rx->station,frame,size)) {
            if(frame[4]&1) {
                trace->group_ccmp_reject+=!authenticated;
                trace->group_llc_reject+=authenticated && !length;
                trace->group_ethernet+=length!=0;
            } else {
                trace->directed_ccmp_reject+=!authenticated;
                trace->directed_llc_reject+=authenticated && !length;
                trace->directed_ethernet+=length!=0;
            }
        }
        if(length) {
            received++;
            bu_ip.received++;
            bu_ip.traffic[bu_ip_classify(bu_ip.ethernet,length,true)].received++;
            bu_ip_observe_ack(bu_ip.ethernet,length,deliver);
            if(deliver)net_handle_ethernet_frame(bu_ip.ethernet,(uint16_t)length);
            rtl_cu_erase(bu_ip.ethernet,length);
        }
    }
    rx->dhcp_trace=NULL;
    bu_rx_fill(rx);
    return received;
}

static uint64_t bu_ip_service(uint64_t budget) {
    if(!bu_ip_current(&bu_ip,bu_ip.generation))return 0;
    bu_ip_dispatch();
    if(!bu_ip_current(&bu_ip,bu_ip.generation))return 0;
    struct bu_rx *rx=bu_ip.rx;
    uint64_t received=bu_ip_receive(rx,budget,true);
    if(rx->posted==rx->consumed || !bu_ip_tx())bu_ip.failed=true;
    return received;
}

static uint64_t bu_ip_poll(void *context,uint64_t budget,bool verbose) {
    (void)verbose;
    return context==&bu_ip && budget?bu_ip_service(budget):0;
}

static bool bu_ip_retry(void *context,uint64_t epoch) {
    return bu_ip_current(context,epoch) && !bu_ip.queued &&
        bu_ip.posted==1 && bu_ip.completed==1;
}

static bool bu_ip_drain(void) {
    for(unsigned i=0;i<BU_IP_POLLS;i++) {
        if(!bu_ip.queued && bu_ip.posted==bu_ip.completed && !bu_ip.rx->device->bulk_pending)return true;
        if(timer_monotonic_us()>=bu_ip.deadline || !bu_ip_current(&bu_ip,bu_ip.generation))break;
        if(!bu_station_prime_rx(bu_ip.rx))break;
        bu_ip_service(0);
    }
    return false;
}

static void bu_ip_log_l3(void) {
    static const char *const names[]={"arp-request","arp-reply","dns","http"};
    for(enum bu_ip_packet kind=BU_IP_ARP_REQUEST;kind<BU_IP_PACKET_COUNT;kind++)
        console_printf("rtl8822bu-l3-%s: generation=%u queued=%u submitted=%u completed=%u received=%u\n",
            names[kind-BU_IP_ARP_REQUEST],bu_ip.generation,(uint64_t)bu_ip.traffic[kind].enqueued,
            (uint64_t)bu_ip.traffic[kind].posted,(uint64_t)bu_ip.traffic[kind].completed,
            (uint64_t)bu_ip.traffic[kind].received);
    const struct net_dns_observation *dns=&bu_ip.probe.dns_observation;
    const struct net_http_observation *http=&bu_ip.probe.http_observation;
    if(bu_ip.desktop)
        console_printf("rtl8822bu-l3-tcp: generation=%u syn_ordinal=%u end=%u syn_polls=%u response_polls=%u\n",
            bu_ip.generation,(uint64_t)bu_ip.syn_ordinal,(uint64_t)http->end_reason,
            (uint64_t)http->syn_polls,(uint64_t)http->response_polls);
    console_printf("rtl8822bu-l3-progress: generation=%u dns_end=%u via_gateway=%u arp_cached=%u arp_queued=%u arp_polls=%u arp_resolved=%u dns_queries=%u dns_polls=%u polls=%u elapsed_us=%u ip_failed=%u protocol_failed=%u\n",
        bu_ip.generation,(uint64_t)dns->end_reason,(uint64_t)dns->via_gateway,(uint64_t)dns->arp_cached,
        (uint64_t)dns->arp_queued,(uint64_t)dns->arp_polls,bu_ip.probe.arp_resolutions,bu_ip.probe.dns_queries,
        (uint64_t)dns->query_polls,bu_ip.probe.polls,bu_ip.probe.last_us-bu_ip.probe.start_us,
        (uint64_t)bu_ip.failed,(uint64_t)bu_ip.probe.protocol_failed);
}

static void bu_ip_prepare(struct bu_upload *up,struct bu_rx *rx,bool desktop) {
    zero_bytes(&bu_ip,sizeof bu_ip);
    bu_ip.up=up;bu_ip.rx=rx;bu_ip.generation=rx->station->generation;bu_ip.desktop=desktop;
    bu_ip.dhcp_rx_completed=rx->completed;
    bu_ip.ops=(struct net_device_ops){
        .name="rtl8822bu-ccmp",.context=&bu_ip,.priority=1,
        .send=bu_ip_send,.poll=bu_ip_poll,.link=bu_ip_link,
    };
    copy_bytes(bu_ip.ops.mac,rx->station->peer.station,sizeof bu_ip.ops.mac);
    bu_ip.io=(struct net_bounded_probe_io){&bu_ip,bu_ip_current,bu_ip_retry};
}

static bool bu_ip_run(struct bu_upload *up,struct bu_rx *rx) {
    if(!net_device_registry_empty())return false;
    bu_ip_prepare(up,rx,false);
    if(!net_device_register(&bu_ip.ops))return false;
    bu_ip.live=bu_ip.accepting=true;
    bu_ip.deadline=timer_monotonic_us()+BU_IP_TIMEOUT_US;
    bu_ip.opened=net_init_bounded_probe() &&
        net_bounded_probe_init(&bu_ip.probe,&bu_ip.io,bu_ip.generation,bu_ip.deadline);
    if(bu_ip.opened) {
        uint32_t remote=0;
        bu_ip.dhcp=net_dhcp_request_bounded(&bu_ip.probe)>0;
        bu_ip.dns=bu_ip.dhcp && net_dns_resolve_bounded(&bu_ip.probe,"example.com",&remote)==0;
        if(bu_ip.dns) {
            int64_t status=net_http_status_bounded(&bu_ip.probe,remote);
            if(status>=200 && status<=599)bu_ip.http=(unsigned)status;
        }
        bu_ip.finished=net_bounded_probe_finish(&bu_ip.probe);
    }
    bu_ip.accepting=false;
    bu_ip.drained=bu_ip_drain();
    bu_ip.live=false;
    bu_ip.retired=net_device_retire(&bu_ip.ops);
    bu_ip.up=NULL;bu_ip.rx=NULL;
    rtl_cu_erase(bu_ip.queue,sizeof bu_ip.queue);
    rtl_cu_erase(bu_ip.plain,sizeof bu_ip.plain);
    rtl_cu_erase(bu_ip.ethernet,sizeof bu_ip.ethernet);
    const struct net_dhcp_observation *dhcp=&bu_ip.probe.dhcp_observation;
    console_printf("rtl8822bu-ip: opened=%u tx=%u completed=%u protected_rx=%u received=%u dhcp=%u dns=%u http=%u finished=%u drained=%u retired=%u failed=%u\n",
        (uint64_t)bu_ip.opened,(uint64_t)bu_ip.posted,(uint64_t)bu_ip.completed,
        (uint64_t)bu_ip.protected_rx,(uint64_t)bu_ip.received,(uint64_t)bu_ip.dhcp,
        (uint64_t)bu_ip.dns,(uint64_t)bu_ip.http,(uint64_t)bu_ip.finished,
        (uint64_t)bu_ip.drained,(uint64_t)bu_ip.retired,(uint64_t)bu_ip.failed);
    console_printf("rtl8822bu-dhcp: discover=%u request=%u accepted_offer=%u accepted_ack=%u end=%u\n",
        dhcp->discover_queued,dhcp->request_queued,dhcp->accepted_offer,dhcp->accepted_ack,dhcp->end_reason);
    console_printf("rtl8822bu-dhcp-rx: frames=%u ipv4=%u udp=%u dhcp=%u offers=%u acks=%u naks=%u rejected=%u first=%u last=%u mask=%x polls=%u elapsed_us=%u\n",
        dhcp->frames,dhcp->ipv4,dhcp->udp,dhcp->dhcp,dhcp->offers,dhcp->acks,
        dhcp->naks,dhcp->rejected,dhcp->first_reject,dhcp->last_reject,dhcp->reject_mask,
        dhcp->polls,dhcp->elapsed_us);
    bu_ip_log_l3();
    const struct bu_ccx_report *syn=&rx->station->syn_tx.radio;
    console_printf("rtl8822bu-syn-radio: tag=%x ordinal=%u rx_pending=%u usb=%u format=%u matches=%u status=%x acked=%u other=%u short=%u conflicts=%u\n",
        (uint64_t)BU_STA_SYN_TAG,(uint64_t)bu_ip.syn_ordinal,(uint64_t)bu_ip.syn_depth,
        (uint64_t)(bu_ip.syn_ordinal && bu_ip.completed>=bu_ip.syn_ordinal),
        (uint64_t)syn->format,(uint64_t)syn->matches,(uint64_t)syn->status,(uint64_t)bu_ccx_acked(syn),
        (uint64_t)syn->other,(uint64_t)syn->short_report,(uint64_t)syn->conflicts);
    if(bu_ip.failed)
        console_printf("rtl8822bu-ip-out: dci=%u pending=%u cc=%u residue=%u\n",
            (uint64_t)rx->device->bulk_dci,(uint64_t)rx->device->bulk_pending,
            (uint64_t)rx->device->bulk_completion,(uint64_t)rx->device->bulk_remaining);
    return bu_ip.http && bu_ip.finished && bu_ip.drained && bu_ip.retired &&
        !bu_ip.failed && bu_ip.completed && bu_ip.received;
}
