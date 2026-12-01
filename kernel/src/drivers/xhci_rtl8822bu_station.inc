/* One-shot Demers2.4 station exchange and optional bounded IP probe. */
enum {
    BU_STA_MAC=0x610, BU_STA_BSSID=0x618,
    BU_STA_GRANTS=0xff00, BU_STA_WLAN_GRANT=0x7700, BU_STA_RX_US=300000,
    BU_STA_AUTH_TAG=0x04, BU_STA_SYN_TAG=0x08,
};

/* rtw88 CCX reports in a USB RX aggregate have a two-byte C2H header.
 * Legacy ID 0x03 and extended ID 0xff/subcommand 0x0f carry the tag and
 * status at different payload offsets. Firmware reports are observational. */
static void bu_station_report(struct bu_station *sta,const uint8_t *data,size_t size) {
    struct bu_tx_observation *tx[]={&sta->syn_tx,&sta->dns_tx,&sta->arp_tx,&sta->request_retry_tx,
        &sta->request_tx,&sta->discover_tx,&sta->m4_tx};
    struct bu_ccx_report *active=&sta->auth_report;
    for(unsigned i=0;i<sizeof tx/sizeof *tx;i++)if(tx[i]->radio.active){active=&tx[i]->radio;break;}
    if(!active->active)return;
    unsigned format,tag_at,status_at;
    if(data[0]==0x03) {
        format=1;tag_at=8;status_at=2;
    } else if(data[0]==0xff && size>=3 && data[2]==0x0f) {
        format=2;tag_at=10;status_at=11;
    } else return;
    if(size<=tag_at || size<=status_at) {
        active->short_report++;
        return;
    }
    unsigned tag=data[tag_at]&0xfc;
    struct bu_ccx_report *report=tag==BU_STA_AUTH_TAG?&sta->auth_report:NULL;
    for(unsigned i=0;!report && i<sizeof tx/sizeof *tx;i++)
        if(tag==tx[i]->tag && tx[i]->radio.active)report=&tx[i]->radio;
    if(!report || !report->active) {
        active->other++;
        return;
    }
    unsigned status=data[status_at]&0xc0;
    if(!report->matches) {
        report->format=format;
        report->status=status;
    } else if(status!=report->status)report->conflicts++;
    report->matches++;
}

static bool bu_ccx_acked(const struct bu_ccx_report *report) {
    return report->matches && !report->status && !report->conflicts;
}

static unsigned bu_station_data_tag(const struct bu_station *sta) {
    /* Seven tags per generation. Reserve 0x04 for Auth and 0x08 for the
     * standalone SYN probe. Adjacent desktop generations use separate tags. */
    return 0x0c+28*((sta->generation-1)%8);
}

static void bu_record_tx_completion(struct bu_tx_observation *trace,const struct xhci_device *d,
                                   uint8_t dci) {
    if(!d->bulk_done || d->bulk_dci!=dci)return;
    trace->completion=d->bulk_completion;
    trace->residue=d->bulk_remaining;
    trace->usb=trace->completion==1 && !trace->residue;
    trace->completed_us=timer_monotonic_us();
}

static void bu_station_print_tx(const char *kind,uint64_t generation,const struct bu_tx_observation *tx) {
    const struct bu_ccx_report *radio=&tx->radio;
    console_printf("rtl8822bu-%s-radio: generation=%u tag=%x rx_pending=%u submitted_us=%u completed_us=%u usb=%u cc=%u residue=%u format=%u matches=%u status=%x acked=%u other=%u short=%u conflicts=%u\n",
        kind,generation,(uint64_t)tx->tag,(uint64_t)tx->depth,tx->submitted_us,tx->completed_us,
        (uint64_t)tx->usb,(uint64_t)tx->completion,(uint64_t)tx->residue,(uint64_t)radio->format,
        (uint64_t)radio->matches,(uint64_t)radio->status,(uint64_t)bu_ccx_acked(radio),
        (uint64_t)radio->other,(uint64_t)radio->short_report,(uint64_t)radio->conflicts);
}

static bool bu_station_out_average(const struct xhci_device *d,const char *phase) {
    uint32_t average=context_read32(d->output_context,BU_OUT_DCI,4)&0xffffu;
    bool verified=average==BU_STATION_OUT_AVERAGE;
    console_printf("rtl8822bu-station-avg: phase=%s dci=%u average=%u verified=%u\n",
        phase,(uint64_t)BU_OUT_DCI,(uint64_t)average,(uint64_t)verified);
    return verified;
}

static bool bu_station_configure(struct bu_upload *up) {
    struct xhci_device *d=up->device;
    /* Linux has both OUT pipes before its first transfer. Keep the slot's
     * endpoint set stable from firmware upload through the first Auth. */
    up->eapol_ready=bu_configure_out_pipe(d,&up->eapol,BU_EAPOL_DCI,BU_BLOCK_BYTES+BU_DESC_BYTES);
    console_printf("rtl8822bu-station-pipes: phase=pre-firmware mgmt=%u eapol=%u configured=%u entries=%u\n",
        (uint64_t)up->out.dci,(uint64_t)BU_EAPOL_DCI,(uint64_t)up->eapol_ready,
        (uint64_t)(context_read32(d->output_context,0,0)>>27));
    return up->eapol_ready && bu_station_out_average(d,"pre-firmware");
}

static bool bu_station_prepare(struct bu_upload *up,struct bu_rx *rx) {
    struct xhci_device *d=up->device;
    bool identity=bytes_equal(up->station,rx->station->peer.station,6);
    bool ready=identity && wifi_hub_check_port(d,up->hub) &&
        bu_rx_cr_verified(d,BU_RX_DMA_CR) && !d->bulk_pending;
    bool verified=ready && up->eapol_ready &&
        (context_read32(d->output_context,0,0)>>27)>=BU_EAPOL_DCI &&
        (context_read32(d->output_context,BU_OUT_DCI,0)&7)==1 &&
        context_read32(d->output_context,BU_OUT_DCI,1)==0x02000016 &&
        (context_read32(d->output_context,BU_EAPOL_DCI,0)&7)==1 &&
        context_read32(d->output_context,BU_EAPOL_DCI,1)==0x02000016 &&
        bu_pipe_dequeue(d,BU_EAPOL_DCI)==(up->eapol.ring_phys|1);
    console_printf("rtl8822bu-station-prepare: bound=%u admitted=%u configured=%u verified=%u\n",
        (uint64_t)identity,(uint64_t)ready,(uint64_t)up->eapol_ready,(uint64_t)verified);
    return verified;
}

static bool bu_station_read_address(struct xhci_device *d,unsigned reg,const uint8_t *address,bool *matches) {
    uint32_t a,b;
    if(!bu_read(d,reg,4,&a) || !bu_read(d,reg+4,2,&b))return false;
    *matches=a==rtl_cu_le32(address) && b==(address[4]|(uint32_t)address[5]<<8);
    return true;
}

static bool bu_station_address(struct xhci_device *d,unsigned reg,const uint8_t *address) {
    bool matches;
    return bu_write(d,reg,4,rtl_cu_le32(address)) && bu_write(d,reg+4,2,address[4]|(uint32_t)address[5]<<8) &&
        bu_station_read_address(d,reg,address,&matches) && matches;
}

static void bu_station_auth_rx_snapshot(struct bu_rx *rx) {
    struct xhci_device *d=rx->device;
    const struct rtl_cu_station_peer *peer=&rx->station->peer;
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    console_printf("rtl8822bu-auth-rx-ring: state=%u posted=%u completed=%u held=%u pending=%u dequeue=%x failed=%u\n",
        (uint64_t)(context_read32(d->output_context,BU_RX_DCI,0)&7),
        (uint64_t)rx->posted,(uint64_t)rx->completed,(uint64_t)(rx->completed-rx->consumed),
        (uint64_t)(rx->posted-rx->completed),bu_rx_cursor(rx),(uint64_t)rx->failed);
    /* Read after the wait, so EP0 polling cannot change the Auth window. */
    uint32_t cr=0,rcr=0,map01=0,map2=0;
    bool mac=false,bssid=false;
    unsigned valid=0;
    if(bu_read(d,BU_CR,2,&cr))valid|=1;
    if(bu_read(d,0x608,4,&rcr))valid|=2;
    if(bu_read(d,0x6a0,4,&map01))valid|=4;
    if(bu_read(d,0x6a4,2,&map2))valid|=8;
    if(bu_station_read_address(d,BU_STA_MAC,peer->station,&mac))valid|=16;
    if(bu_station_read_address(d,BU_STA_BSSID,peer->bssid,&bssid))valid|=32;
    console_printf("rtl8822bu-auth-rx-filters: valid=%x cr=%x rcr=%x map01=%x map2=%x mac_match=%u bssid_match=%u\n",
        (uint64_t)valid,(uint64_t)cr,(uint64_t)rcr,(uint64_t)map01,(uint64_t)map2,(uint64_t)mac,(uint64_t)bssid);
}

/* Read only after the first management OUT times out, before disabling TX.
 * EP0 may dispatch a late OUT event. Preserve the original failure. */
static void bu_station_trace_auth(struct bu_upload *up) {
    struct xhci_device *d=up->device;
    uint32_t cr=0,pause=0,dma=0,empty=0,high=0,public_pages=0;
    unsigned valid=0;
    if(bu_read(d,BU_CR,2,&cr))valid|=1;
    if(bu_read(d,BU_TXPAUSE,1,&pause))valid|=2;
    if(bu_read(d,0x210,4,&dma))valid|=4; /* TXDMA_STATUS */
    if(bu_read(d,0x41a,2,&empty))valid|=8; /* TXPKT_EMPTY */
    if(bu_read(d,0x230,4,&high))valid|=16;
    if(bu_read(d,0x240,4,&public_pages))valid|=32;
    console_printf("rtl8822bu-auth-device: valid=%x cr=%x pause=%x dma=%x empty=%x hpq=%x pubq=%x pending=%u cc=%u\n",
        (uint64_t)valid,(uint64_t)cr,(uint64_t)pause,(uint64_t)dma,(uint64_t)empty,
        (uint64_t)high,(uint64_t)public_pages,(uint64_t)d->bulk_pending,(uint64_t)d->bulk_completion);
}

static bool bu_station_prime_rx(struct bu_rx *rx) {
    if(rx->failed || bu_rx_owner!=rx)return false;
    /* This caller starts a new receive window. Drop the completed backlog. */
    rx->consumed=rx->completed;
    rx->frame_offset=0;
    bu_rx_fill(rx);
    return rx->posted-rx->completed==BU_RX_DEPTH;
}

static bool bu_station_send_control(struct bu_upload *up,const char *phase) {
    uint8_t phydm[sizeof bu_h2c_phydm];
    copy_bytes(phydm,bu_h2c_phydm,sizeof phydm);
    phydm[6]=2;
    return bu_send(up,phydm,sizeof phydm,phase);
}

static bool bu_station_early_control(struct bu_upload *up,struct bu_rx *rx) {
    struct xhci_device *d=up->device;
    uint32_t wp=0,rp=0;
    bool gated=bu_rx_cr_verified(d,BU_H2C_CR);
    bool cursor_valid=!d->bulk_pending && bu_h2c_cursor(d,&wp,&rp);
    bool empty=cursor_valid && wp==rp;
    unsigned ring_index=up->out.enqueue;
    bool ready=gated && empty && ring_index==up->packets+2 && bu_station_prime_rx(rx);
    unsigned depth=rx->posted-rx->completed;
    uint64_t start=timer_monotonic_us();
    bool sent=ready && bu_station_send_control(up,"early-control");
    rx->station->control_return_us=timer_monotonic_us();
    console_printf("rtl8822bu-early-control-out: id=%x seq=%u dci=%u bytes=%u ready=%u wp=%x rp=%x rx_pending=%u usb=%u elapsed_us=%u cc=%u residue=%u pending=%u cursor_valid=%u empty=%u ring_index=%u gated=%u\n",
        (uint64_t)bu_h2c_phydm[2],(uint64_t)2,(uint64_t)up->out.dci,(uint64_t)(sizeof bu_h2c_phydm+BU_DESC_BYTES),
        (uint64_t)ready,(uint64_t)wp,(uint64_t)rp,(uint64_t)depth,(uint64_t)sent,
        rx->station->control_return_us-start,(uint64_t)(ready?d->bulk_completion:0),
        (uint64_t)(ready?d->bulk_remaining:0),(uint64_t)d->bulk_pending,(uint64_t)cursor_valid,(uint64_t)empty,
        (uint64_t)ring_index,(uint64_t)gated);
    if(!sent)return false;
    bool drained=bu_h2c_wait_drain(d,wp,&wp,&rp);
    console_printf("rtl8822bu-early-control-drain: wp=%x rp=%x drained=%u\n",
        (uint64_t)wp,(uint64_t)rp,(uint64_t)drained);
    return drained;
}

/* One probe per cold boot. Keep the original command bytes and ring index.
 * A failed or pending transfer goes straight to the existing retirement path. */
static const char *bu_station_control(struct bu_upload *up,struct bu_rx *rx,const char *phase,
                                    uint32_t expected_cr,uint32_t expected_pause) {
    struct xhci_device *d=up->device;
    uint32_t cr=0,pause=0,grant=0,wp=0,rp=0;
    bool passive=rx->station->cut<BU_CUT_GRANT;
    uint32_t grant_mask=passive?BU_RX_RF_GRANT_MASK:BU_STA_GRANTS;
    uint32_t grant_expected=passive?BU_RX_RF_GRANT_LOW:BU_STA_WLAN_GRANT;
    unsigned index=up->out.enqueue;
    bool ready=wifi_hub_check_port(d,up->hub) && bu_read(d,BU_CR,2,&cr) && (cr&0xff)==expected_cr &&
        bu_read(d,BU_TXPAUSE,1,&pause) && pause==expected_pause &&
        bu_rx_rf_grant_read(d,&grant) && (expected_cr!=BU_RX_SCAN_CR || (grant&grant_mask)==grant_expected) &&
        (context_read32(d->output_context,BU_OUT_DCI,0)&7)==1 &&
        bu_station_out_average(d,"station-cut") &&
        !d->bulk_pending && bu_h2c_cursor(d,&wp,&rp) && wp==rp &&
        index==up->packets+2 && bu_station_prime_rx(rx);
    unsigned depth=rx->posted-rx->completed;
    uint64_t start=timer_monotonic_us();
    bool sent=ready && bu_station_send_control(up,"station-cut");
    rx->station->control_return_us=timer_monotonic_us();
    uint64_t elapsed=rx->station->control_return_us-start;
    up->trace_cut_stop=ready && !sent && d->bulk_pending;
    uint32_t after_wp=wp,after_rp=rp;
    bool drained=sent && bu_h2c_wait_drain(d,wp,&after_wp,&after_rp);
    console_printf("rtl8822bu-station-cut: phase=%s ready=%u cr=%x pause=%x grant=%x rx_pending=%u ring_index=%u wp=%x rp=%x usb=%u elapsed_us=%u cc=%u residue=%u pending=%u drained=%u after_wp=%x after_rp=%x\n",
        phase,(uint64_t)ready,(uint64_t)cr,(uint64_t)pause,(uint64_t)grant,(uint64_t)depth,(uint64_t)index,
        (uint64_t)wp,(uint64_t)rp,(uint64_t)sent,elapsed,(uint64_t)(ready?d->bulk_completion:0),
        (uint64_t)(ready?d->bulk_remaining:0),(uint64_t)d->bulk_pending,(uint64_t)drained,
        (uint64_t)after_wp,(uint64_t)after_rp);
    return !ready?"station-cut-admission":!sent?"station-cut-out":!drained?"station-cut-drain":NULL;
}

static const char *bu_station_probe(struct bu_upload *up,struct bu_rx *rx,const char *phase,
                                    uint32_t expected_cr,uint32_t expected_pause) {
    const char *failure=bu_station_control(up,rx,phase,expected_cr,expected_pause);
    return failure?failure:"station-cut-complete";
}

static const char *bu_station_radio(struct bu_upload *up,struct bu_rx *rx) {
    struct xhci_device *d=up->device;
    enum bu_station_cut cut=rx->station->cut;
    uint32_t grant,pause;
    if(!wifi_hub_check_port(d,up->hub) || !bu_rx_scan_guard(d) || !bu_station_out_average(d,"pre-auth"))
        return "station-radio-guard";
    if(!bu_station_address(d,BU_STA_MAC,rx->station->peer.station))return "station-mac";
    if(cut==BU_CUT_MAC)return bu_station_probe(up,rx,"station-mac",BU_RX_SCAN_CR,0xff);
    if(!bu_station_address(d,BU_STA_BSSID,rx->station->peer.bssid))return "station-bssid";
    if(cut==BU_CUT_BSSID)return bu_station_probe(up,rx,"bssid",BU_RX_SCAN_CR,0xff);
    if(!bu_rx_rf_grant_read(d,&grant))return "station-grant-read";
    /* Snapshot the three fields left untouched by the passive inhibit. */
    rx->rf_grant_saved=(grant&~BU_RX_RF_GRANT_MASK)|(rx->rf_grant_saved&BU_RX_RF_GRANT_MASK);
    rx->rf_grant_mask=BU_STA_GRANTS;
    rx->rf_grant_touched=true;
    if(!bu_rx_rf_grant_write(d,(grant&~BU_STA_GRANTS)|BU_STA_WLAN_GRANT))return "station-grant-write";
    if(cut==BU_CUT_GRANT)return bu_station_probe(up,rx,"rf-grant",BU_RX_SCAN_CR,0xff);
    if(!bu_write(d,BU_TXPAUSE,1,0) || !bu_read(d,BU_TXPAUSE,1,&pause) || pause)return "station-unpause";
    return cut==BU_CUT_UNPAUSE?bu_station_probe(up,rx,"tx-unpause",BU_RX_SCAN_CR,0):NULL;
}

static bool bu_station_send(struct bu_upload *up,struct bu_rx *rx,enum rtl_cu_station_tx type,
                            const uint8_t *body,size_t size) {
    struct xhci_device *d=up->device;
    struct bu_station *sta=rx->station;
    if(rx->failed || d->bulk_pending || !wifi_hub_check_port(d,up->hub))return false;
    if(type==RTL_CU_AUTH && bu_rx_preserved_station(rx)) {
        uint32_t wp=0,rp=0;
        bool valid=bu_h2c_cursor(d,&wp,&rp);
        console_printf("rtl8822bu-pre-auth-queue: wp=%x rp=%x valid=%u\n",
            (uint64_t)wp,(uint64_t)rp,(uint64_t)valid);
        if(!valid)return false;
    }
    if(type==RTL_CU_AUTH && !bu_station_prime_rx(rx))return false;
    if(bu_rx_preserved_station(rx)) {
        if(rx->failed || bu_rx_owner!=rx)return false;
        bu_rx_fill(rx);
        unsigned pending=rx->posted-rx->completed;
        unsigned held=rx->completed-rx->consumed;
        unsigned needed=BU_RX_DEPTH-pending;
        if(needed && held>=needed && bu_rx_budget(rx)>=needed) {
            /* The previous phase has consumed its reply. Retire only enough
             * pre-submit completions to make room for the next reply. */
            rx->consumed+=needed;
            rx->frame_offset=0;
            bu_rx_fill(rx);
            unsigned before=pending;
            pending=rx->posted-rx->completed;
            console_printf("rtl8822bu-rx-reclaim: frame=%u pending_before=%u held=%u recycled=%u pending_after=%u\n",
                (uint64_t)type,(uint64_t)before,(uint64_t)held,(uint64_t)needed,(uint64_t)pending);
        }
        console_printf("rtl8822bu-station-depth: frame=%u pending=%u held=%u\n",
            (uint64_t)type,(uint64_t)pending,(uint64_t)(rx->completed-rx->consumed));
        if(pending!=BU_RX_DEPTH)return false;
    }
    uint8_t frame[RTL_CU_STATION_TX_MAX];
    size_t length=rtl_cu_station_tx(&sta->peer,type,++sta->sequence,sta->reply.qos,
        body,size,frame,sizeof frame);
    if(length<=32)return false;
    length-=32;
    bool key=type==RTL_CU_M2 || type==RTL_CU_M4;
    struct xhci_bulk_endpoint *ep=key?&up->eapol:&up->out;
    uint8_t *tx=up->packet;
    zero_bytes(tx,BU_DESC_BYTES+length);
    tx[0]=(uint8_t)length;
    tx[1]=(uint8_t)(length>>8);
    tx[2]=BU_DESC_BYTES;
    tx[3]=key?0x04:0x84; /* LS, and disable queue sequence on management. */
    tx[5]=key?7:0x12;
    tx[6]=8; /* 2.4 GHz legacy 1 Mbps rate table. */
    tx[13]=5; /* Use a fixed rate and disable fallback. */
    bool trace_m4=sta->desktop && type==RTL_CU_M4;
    if(type==RTL_CU_AUTH || trace_m4) {
        /* Auth retains the captured Linux tag. Desktop M4 gets its own tag. */
        tx[10]=1u<<3; /* SPE_RPT, word 2 bit 19. */
        tx[24]=trace_m4?bu_station_data_tag(sta):BU_STA_AUTH_TAG;
    }
    if(key) {
        tx[36]=(uint8_t)(sta->sequence<<4);
        tx[37]=(uint8_t)(sta->sequence>>4);
    } else tx[33]=0x80; /* Management uses hardware sequence on port zero. */
    uint16_t checksum=0;
    for(unsigned i=0;i<32;i+=2)checksum^=tx[i]|(uint16_t)tx[i+1]<<8;
    tx[28]=(uint8_t)checksum;tx[29]=(uint8_t)(checksum>>8);
    copy_bytes(tx+BU_DESC_BYTES,frame+32,length);
    rtl_cu_erase(frame,sizeof frame);
    unsigned depth=rx->posted-rx->completed;
    uint64_t control_gap=type==RTL_CU_AUTH?timer_monotonic_us()-sta->control_return_us:0;
    if(type==RTL_CU_AUTH)sta->auth_trace.rx_before=rx->completed;
    if(trace_m4)sta->m4_tx=(struct bu_tx_observation){.tag=tx[24],.depth=depth,
        .submitted_us=timer_monotonic_us(),.radio.active=true};
    uint64_t index=ep->enqueue;
    bool sent=bu_post_out(up,ep,(unsigned)(length+BU_DESC_BYTES),true,"station");
    if(trace_m4 && index!=ep->enqueue)bu_record_tx_completion(&sta->m4_tx,d,ep->dci);
    if(type==RTL_CU_AUTH)console_printf("rtl8822bu-auth-timing: control_to_auth_us=%u rx_pending=%u\n",
        control_gap,(uint64_t)depth);
    if(type==RTL_CU_AUTH)console_printf("rtl8822bu-auth-descriptor: dci=%u bytes=%u report_byte=%x tag=%x checksum=%x\n",
        (uint64_t)ep->dci,(uint64_t)(length+BU_DESC_BYTES),(uint64_t)tx[10],(uint64_t)tx[24],(uint64_t)checksum);
    if(!sent && type==RTL_CU_AUTH && d->bulk_pending) {
        up->trace_auth_stop=true;
        bu_station_trace_auth(up);
    }
    if(!d->bulk_pending)rtl_cu_erase(tx,BU_DESC_BYTES+length);
    console_printf("rtl8822bu-station-tx: frame=%u dci=%u usb=%u cc=%u residue=%u pending=%u\n",
        (uint64_t)type,(uint64_t)ep->dci,(uint64_t)sent,(uint64_t)d->bulk_completion,
        (uint64_t)d->bulk_remaining,(uint64_t)d->bulk_pending);
    return sent;
}

static void bu_station_auth_air(struct bu_station *sta,const uint8_t *frame,size_t length,bool bad) {
    if(length<24 || (frame[0]&0x0f) || !bytes_equal(frame+10,sta->peer.bssid,6) ||
       !bytes_equal(frame+16,sta->peer.bssid,6))return;
    struct bu_auth_trace *trace=&sta->auth_trace;
    unsigned subtype=frame[0]&0xf0;
    bool directed=bytes_equal(frame+4,sta->peer.station,6);
    if(bad) {
        trace->ap_auth_bad+=subtype==0xb0 && directed;
        return;
    }
    trace->ap_management++;
    trace->ap_beacons+=subtype==0x80;
    trace->ap_unicast+=directed;
    trace->ap_auth+=subtype==0xb0 && directed;
}

static bool bu_station_ap_data(const struct bu_station *sta,const uint8_t *frame,size_t size) {
    return size>=24 && (frame[0]&0x0c)==0x08 && (frame[1]&0x43)==0x42 &&
        bytes_equal(frame+10,sta->peer.bssid,6) &&
        ((frame[4]&1) || bytes_equal(frame+4,sta->peer.station,6));
}

static void bu_station_dhcp_beacon(struct bu_dhcp_rx_trace *t,const uint8_t *frame,size_t size) {
    t->beacons++;
    for(size_t pos=36;size-pos>=2;) {
        unsigned tag=frame[pos],bytes=frame[pos+1];
        pos+=2;
        if(bytes>size-pos)return;
        if(tag==5) {
            /* A zero DTIM count announces this beacon's group delivery slot.
             * TIM bitmap-control bit 0 advertises buffered group traffic. */
            if(bytes>=4 && !frame[pos] && frame[pos+1]) {
                t->last_dtim_us=timer_monotonic_us();
                if(!t->dtim)t->first_dtim_us=t->last_dtim_us;
                t->dtim++;
                t->dtim_group+=(frame[pos+2]&1)!=0;
            }
            return;
        }
        pos+=bytes;
    }
}

static void bu_station_dhcp_record(struct bu_rx *rx,uint32_t desc,uint32_t meta,
    const uint8_t *frame,size_t length) {
    struct bu_dhcp_rx_trace *t=rx->dhcp_trace;
    bool c2h=(meta&(1u<<28))!=0,crc=(desc&0x4000)!=0,icv=(desc&0x8000)!=0;
    t->records++;
    t->c2h+=c2h;
    t->crc+=crc;
    t->icv+=icv;
    if(!c2h && !crc && !icv && length>=40 && (frame[0]&0xfc)==0x80 &&
       bytes_equal(frame+10,rx->station->peer.bssid,6) && bytes_equal(frame+16,rx->station->peer.bssid,6))
        bu_station_dhcp_beacon(t,frame,length-4);
    if(c2h || length<4 || !bu_station_ap_data(rx->station,frame,length-4))return;
    if(frame[4]&1) {
        t->group++;
        t->group_crc+=crc;
        t->group_icv+=icv;
        /* The rtw88 RX descriptor reports hardware decryption for a
         * nonzero encryption type when SWDEC is clear. */
        t->group_hw_decrypted+=(desc&(7u<<20)) && !(desc&(1u<<27));
    } else t->directed++;
}

/* The current completion stays owned while a returned MPDU is in use. */
static bool bu_station_next_frame(struct bu_rx *rx,const uint8_t **mpdu,size_t *size) {
    struct bu_auth_trace *auth=&rx->station->auth_trace;
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    while(rx->consumed<rx->completed) {
        unsigned slot=rx->consumed%rx->slots;
        const uint8_t *data=rx->buffer+slot*BU_RX_BYTES;
        size_t actual=rx->actual[slot];
        while(rx->frame_offset<=actual && actual-rx->frame_offset>=24) {
            const uint8_t *row=data+rx->frame_offset;
            uint32_t desc=rtl_cu_le32(row),meta=rtl_cu_le32(row+8);
            size_t prefix=24+8*((desc>>16)&15)+((desc>>24)&3),length=desc&0x3fff;
            if(!length || prefix+length>actual-rx->frame_offset) {
                if(auth->waiting)auth->bad_length++;
                if(rx->dhcp_trace)rx->dhcp_trace->bad_length++;
                break;
            }
            rx->frame_offset+=(prefix+length+7u)&~7u;
            if(rx->dhcp_trace)bu_station_dhcp_record(rx,desc,meta,row+prefix,length);
            if(auth->waiting) {
                auth->records++;
                auth->crc+=(desc&0x4000)!=0;
                auth->icv+=(desc&0x8000)!=0;
                auth->c2h+=(meta&(1u<<28))!=0;
                if(!(meta&(1u<<28)) && length>4)
                    bu_station_auth_air(rx->station,row+prefix,length-4,(desc&0xc000)!=0);
            }
            if(desc&0xc000)continue;
            if(meta&(1u<<28)) {
                bu_station_report(rx->station,row+prefix,length);
                continue;
            }
            if(length<=4)continue;
            if(auth->waiting && (row[prefix]&0xfc)==0xb0)auth->subtype++;
            *mpdu=row+prefix;
            *size=length-4;
            return true;
        }
        rx->frame_offset=0;
        rx->consumed++;
        bu_rx_fill(rx);
    }
    return false;
}

static bool bu_station_wait(struct bu_rx *rx,enum rtl_cu_station_tx wanted) {
    struct bu_station *sta=rx->station;
    uint64_t start=timer_monotonic_us();
    for(unsigned spin=0;spin<XHCI_TRANSFER_TIMEOUT && !rx->failed;spin++) {
        struct xhci_trb event;
        if(poll_event(&event))dispatch_transfer_event(&event);
        if(rx->failed || rx->posted==rx->consumed || device_removed(rx->device))return false;
        if(bu_rx_preserved_station(rx))bu_rx_fill(rx);
        const uint8_t *frame;
        size_t size;
        while(bu_station_next_frame(rx,&frame,&size)) {
            if(wanted==RTL_CU_AUTH || wanted==RTL_CU_ASSOC) {
                enum rtl_cu_station_reply match=rtl_cu_station_reply(&sta->peer,wanted,frame,size,&sta->reply);
                if(wanted==RTL_CU_AUTH && match!=RTL_CU_REPLY_OTHER) {
                    sta->auth_trace.reply=match;
                    sta->auth_trace.reply_status=sta->reply.status;
                }
                if(match!=RTL_CU_REPLY_OTHER)return match==RTL_CU_REPLY_OK;
            } else {
                const uint8_t *eapol;
                size_t length;
                if(!rtl_cu_station_eapol(&sta->peer,frame,size,&eapol,&length))continue;
                /* Skip a retransmitted M1 after our M2. */
                if(wanted==RTL_CU_M4 && !(eapol[5]&1))continue;
                return wpa2_hs_receive(&sta->handshake,sta->generation,sta->peer.bssid,
                    sta->peer.station,eapol,length);
            }
        }
        if((spin&255u)==0 && timer_monotonic_us()-start>=BU_STA_RX_US)break;
        __asm__ volatile("pause");
    }
    return false;
}

static bool bu_station_key_tx(struct bu_upload *up,struct bu_rx *rx,enum rtl_cu_station_tx type) {
    struct wpa2_handshake *hs=&rx->station->handshake;
    uint8_t key[121];
    size_t length=wpa2_hs_emit(hs,rx->station->generation,key,sizeof key);
    bool sent=length && bu_station_send(up,rx,type,key,length);
    rtl_cu_erase(key,sizeof key);
    return length && wpa2_hs_tx_result(hs,rx->station->generation,sent?WPA2_HS_CONFIRMED:
        up->device->bulk_pending?WPA2_HS_UNCERTAIN:WPA2_HS_REFUSED) && sent;
}

static bool bu_station_install_keys(struct bu_station *sta) {
    struct wpa2_hs_keys exported={0};
    bool ready=wpa2_hs_take_keys(&sta->handshake,sta->generation,&exported) &&
        wpa2_ccmp_install(&sta->keys,&sta->handshake,&exported);
    rtl_cu_erase(&exported,sizeof exported);
    return ready && wpa2_hs_install_result(&sta->handshake,sta->generation,WPA2_HS_CONFIRMED);
}

#include "xhci_rtl8822bu_ip.inc"

static bool bu_station_join(struct bu_upload *up,struct bu_rx *rx) {
    struct bu_station *sta=rx->station;
    struct wpa2_hs_peer binding={.rsne_size=sta->peer.rsne_size};
    copy_bytes(binding.aa,sta->peer.bssid,6);
    copy_bytes(binding.spa,sta->peer.station,6);
    copy_bytes(binding.rsne,sta->peer.rsne,binding.rsne_size);
    uint8_t nonce[32]={0};
#ifdef SRVROS_RTL8822BU_STATION_TEST
    extern bool bu_test_station_nonce(uint8_t out[32]);
    bool fresh=bu_test_station_nonce(nonce);
#else
    bool fresh=wpa2_nonce_generate(nonce);
#endif
    fresh=fresh && wpa2_hs_start(&sta->handshake,&binding,sta->pmk,nonce,sta->generation);
    rtl_cu_erase(nonce,sizeof nonce);
    if(fresh && !bu_station_radio(up,rx)) {
        struct bu_auth_trace *trace=&sta->auth_trace;
        trace->usb=bu_station_send(up,rx,RTL_CU_AUTH,NULL,0);
        sta->auth_report.active=trace->usb;
        if(trace->usb) {
            uint64_t start=timer_monotonic_us();
            trace->waiting=true;
            sta->auth=bu_station_wait(rx,RTL_CU_AUTH);
            trace->waiting=false;
            trace->elapsed_us=timer_monotonic_us()-start;
            trace->rx_completed=rx->completed-trace->rx_before;
            if(!sta->auth && !rx->failed && !device_removed(rx->device))bu_station_auth_rx_snapshot(rx);
        }
        sta->assoc=sta->auth && bu_station_send(up,rx,RTL_CU_ASSOC,NULL,0) && bu_station_wait(rx,RTL_CU_ASSOC);
        sta->m1=sta->assoc && bu_update(up->device,BU_CR+2,1,3,2) && bu_station_wait(rx,RTL_CU_M2);
        sta->m2=sta->m1 && bu_station_key_tx(up,rx,RTL_CU_M2);
        sta->m3=sta->m2 && bu_station_wait(rx,RTL_CU_M4);
        sta->m4=sta->m3 && bu_station_install_keys(sta) && bu_station_key_tx(up,rx,RTL_CU_M4) &&
            wpa2_ccmp_activate(&sta->keys,&sta->handshake);
    }
    return sta->m4;
}

static bool bu_station_close(struct bu_upload *up,struct bu_rx *rx,bool allow_leave) {
    struct bu_station *sta=rx->station;
    if(allow_leave && sta->auth && !rx->failed && !up->device->bulk_pending && timer_delay_us(25000))
        sta->leave=bu_station_send(up,rx,RTL_CU_LEAVE,NULL,0) && timer_delay_us(25000);
    sta->keys_erased=sta->keys.phase==WPA2_CCMP_EMPTY ||
        (wpa2_ccmp_retire(&sta->keys,sta->generation) && wpa2_ccmp_erased(&sta->keys,sta->generation));
    if(sta->handshake.phase!=WPA2_HS_EMPTY)
        sta->keys_erased=wpa2_hs_retire(&sta->handshake,sta->generation,sta->keys_erased) && sta->keys_erased;
    const struct bu_auth_trace *trace=&sta->auth_trace;
    if(sta->m4_tx.tag)bu_station_print_tx("m4",sta->generation,&sta->m4_tx);
    if(sta->discover_tx.tag)bu_station_print_tx("discover",sta->generation,&sta->discover_tx);
    if(sta->request_tx.tag)bu_station_print_tx("request",sta->generation,&sta->request_tx);
    if(sta->request_retry_tx.tag)bu_station_print_tx("request-retry",sta->generation,&sta->request_retry_tx);
    if(sta->arp_tx.tag)bu_station_print_tx("arp",sta->generation,&sta->arp_tx);
    if(sta->dns_tx.tag)bu_station_print_tx("dns",sta->generation,&sta->dns_tx);
    if(bu_ip.desktop && sta->syn_tx.tag)bu_station_print_tx("syn",sta->generation,&sta->syn_tx);
    console_printf("rtl8822bu-auth-rx: usb=%u completed=%u records=%u malformed=%u crc=%u icv=%u c2h=%u subtype=%u reply=%u status=%u elapsed_us=%u\n",
        (uint64_t)trace->usb,(uint64_t)trace->rx_completed,(uint64_t)trace->records,
        (uint64_t)trace->bad_length,(uint64_t)trace->crc,(uint64_t)trace->icv,(uint64_t)trace->c2h,
        (uint64_t)trace->subtype,(uint64_t)trace->reply,(uint64_t)trace->reply_status,trace->elapsed_us);
    console_printf("rtl8822bu-auth-air: ap_beacons=%u ap_mgmt=%u ap_unicast=%u ap_auth=%u ap_auth_bad=%u\n",
        (uint64_t)trace->ap_beacons,(uint64_t)trace->ap_management,(uint64_t)trace->ap_unicast,
        (uint64_t)trace->ap_auth,(uint64_t)trace->ap_auth_bad);
    const struct bu_ccx_report *report=&sta->auth_report;
    console_printf("rtl8822bu-auth-report: tag=%x format=%u matches=%u status=%x acked=%u other=%u short=%u conflicts=%u\n",
        (uint64_t)BU_STA_AUTH_TAG,(uint64_t)report->format,(uint64_t)report->matches,
        (uint64_t)report->status,(uint64_t)bu_ccx_acked(report),
        (uint64_t)report->other,(uint64_t)report->short_report,(uint64_t)report->conflicts);
    console_printf("rtl8822bu-wpa2: auth=%u assoc=%u aid=%u status=%u m1=%u m2=%u m3_mic=%u m4_usb=%u leave=%u erased=%u\n",
        (uint64_t)sta->auth,(uint64_t)sta->assoc,(uint64_t)sta->reply.aid,(uint64_t)sta->reply.status,
        (uint64_t)sta->m1,(uint64_t)sta->m2,(uint64_t)sta->m3,(uint64_t)sta->m4,
        (uint64_t)sta->leave,(uint64_t)sta->keys_erased);
    return sta->leave && sta->keys_erased;
}

static const char *bu_station_exchange(struct bu_upload *up,struct bu_rx *rx) {
    bool joined=bu_station_join(up,rx);
    bool ip_ok=!joined || rx->station->cut!=BU_STATION_IP || bu_ip_run(up,rx);
    bool closed=bu_station_close(up,rx,true);
    if(!ip_ok)return "station-ip";
    return joined && closed?NULL:"station-exchange";
}
