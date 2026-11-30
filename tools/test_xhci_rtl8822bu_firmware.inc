bool bu_test_station_nonce(uint8_t out[32]) {
    memcpy(out,hs_sn,sizeof hs_sn);
    return true;
}

enum bu_firmware_fault {
    BU_FW_OK,BU_FW_FLASH,BU_FW_COLD_LATCH,BU_FW_COLD_DMA_BUSY,BU_FW_OTHER_LATCH,BU_FW_OTHER_STATUS,
    BU_FW_IMAGE,BU_FW_WARM,BU_FW_ENTRY_MCU,BU_FW_PLATFORM_MCU,
    BU_FW_SHORT,BU_FW_MISSING,BU_FW_CHECKSUM,BU_FW_NOT_READY,BU_FW_BAD_STOP,BU_FW_BUSY,
    BU_BOARD_OK,BU_BOARD_BAD_BANK,BU_BOARD_BAD_MODE,BU_BOARD_WRONG_ADDR,
    BU_BOARD_WRONG_RFE,BU_BOARD_NO_REPLY,BU_BOARD_WRONG_FEATURE,BU_BOARD_NO_ACK,BU_BOARD_BAD_STOP,
    BU_PHY_OK,BU_PHY_BAD_PROFILE,BU_PHY_BAD_CRYSTAL,BU_PHY_STUCK_RF,
    BU_RX_OK,BU_RX_TIMEOUT,BU_RX_WRONG_EVENT,BU_RX_BAD_STOP,BU_RX_TUNE_FAIL,BU_RX_CLOSING,
    BU_RX_LLT_STUCK,BU_RX_FILTER_DRIFT,
    BU_RX_DEPTH_OK,BU_RX_DEPTH_TIMEOUT,BU_RX_DEPTH_TRANSITION,BU_RX_EARLY_VALID,BU_RX_SEC_RESTORE_DRIFT,BU_RX_SEC_SETUP_DRIFT,
    BU_RX_FIFO_BOUNDARY_DRIFT,BU_RX_FIFO_RESTORE_DRIFT,BU_RX_EP_AVG_DRIFT,BU_RX_DEPTH_DUPLICATE,BU_RX_EARLY_STALE,BU_RX_EARLY_FW_SHORT,
    BU_RX_PAUSE_RESET,BU_RX_PAUSE_REFUSED,
    BU_RX_MAC_SELECTOR_DRIFT,BU_RX_MAC_RESET_BUSY,BU_RX_MAC_RESTORE_DRIFT,
    BU_RX_GRANT_ADMIT_DRIFT,BU_RX_GRANT_LOST,BU_RX_GRANT_RESTORE_DRIFT,
    BU_H2C_BAD_LIMIT,BU_H2C_INIT_STUCK,BU_H2C_BAD_ENTRY,BU_H2C_OUT_SHORT,BU_H2C_OUT_MISSING,
    BU_H2C_OUT_WRONG_TRB,BU_H2C_UNDRAINED,BU_H2C_RESTORE_DRIFT,
    BU_STA_OK,BU_STA_BAD_MIC,BU_STA_WRONG_OUT,BU_STA_AUTH_PENDING,BU_STA_OUT_AVG_DRIFT,BU_STA_CONTROL_PENDING,
    BU_STA_QUEUE_REBASED,BU_STA_QUEUE_BUSY,BU_STA_QUEUE_INVALID,BU_STA_CONTROL_UNDRAINED,
    BU_STA_CUT_RX_ONLY,BU_STA_CUT_SECURITY,BU_STA_CUT_DMA,BU_STA_CUT_FIFO,
    BU_STA_CUT_SCAN_ENABLE,BU_STA_CUT_BEACON,BU_STA_CUT_MAC,BU_STA_CUT_BSSID,
    BU_STA_CUT_GRANT,BU_STA_CUT_UNPAUSE,
    BU_STA_CUT_PENDING,BU_STA_CUT_UNDRAINED,BU_STA_CUT_NO_BEACON,
    BU_STA_TRACE_RESTORE,BU_STA_TRACE_SECURITY,BU_STA_TRACE_DMA,BU_STA_TRACE_INVALID,
    BU_STA_BITS_OK,BU_STA_BITS_RESET0,BU_STA_BITS_RESET2,BU_STA_BITS_RESET5,
    BU_STA_PRESERVE_OK,BU_STA_PRESERVE_PENDING,
    BU_STA_ASSOC_PRESERVE_OK,BU_STA_ASSOC_PRESERVE_AUTH_PENDING,BU_STA_ASSOC_PRESERVE_BAD_MIC,
    BU_STA_ASSOC_PRESERVE_CONTROL_PENDING,
    BU_STA_IP,
};

#ifdef SRVROS_RTL8188CU_IP_TEST
static bool bu_station_ip_fixture,bu_station_ip_no_offer,bu_station_ip_stall,bu_station_ip_backlog;
static bool bu_station_ip_no_arp,bu_station_ip_auth_no_reply;
static bool bu_station_ip_auth_ack_no_reply;
static bool bu_station_ip_syn_noack,bu_station_desktop_fixture,bu_station_desktop_no_offer;
static bool bu_station_desktop_late_ack;
enum bu_test_dhcp_delivery {
    BU_TEST_DHCP_NORMAL, BU_TEST_DHCP_REQUEST_DROPPED,
    BU_TEST_DHCP_ACK_MISSING, BU_TEST_DHCP_ACK_DELAYED,
    BU_TEST_DHCP_RETRY_RECOVERS, BU_TEST_DHCP_ACK_BEATS_RETRY, BU_TEST_DHCP_NAK,
};
static enum bu_test_dhcp_delivery bu_test_dhcp_delivery;
static bool bu_station_desktop_retry_blocked,bu_station_desktop_diagnostics_offline;
static unsigned bu_test_replug_case;
static bool (*bu_test_replug_check)(void);
static bool bu_test_replug_checks_fail;
static void bu_test_replug_assert(bool safe);
static bool bu_test_desktop_begin(void *);
static bool bu_test_desktop_running(void *);
enum { BU_TEST_RX_LIMIT_NOISE=45, BU_TEST_RX_LINK_STOP_NOISE=115, BU_TEST_RX_WRAP_NOISE=117 };
static unsigned bu_station_ip_rx_noise;
static void bu_test_ip_tx(const uint8_t *,size_t);
static void bu_test_ip_rx(void);
static void bu_test_ip_out_event(uint64_t pointer);
#endif

static struct {
    const uint8_t *image,*phy;
    uint8_t reg[65536];
    uint64_t ring,cursor,packet,rx_ring,rx_cursor;
    uint64_t eapol_cursor;
    uint32_t written;
    unsigned posted,ddma,configure,stop,echoes,register_writes,latch_clears,efuse_reads,feature_acks;
    uint8_t echo;
    bool echo_expected,phy_started;
    unsigned phy_writes,phy_delays,pause_writes;
    unsigned rx_posts,rx_stops,rx_noise,rx_links,channel_writes,rx_samples,rx_page_writes,rx_llt_polls,h2c_setup,h2c_posts;
    unsigned out_state_logs,out_event_logs,out_device_logs;
    unsigned h2c_status_writes,h2c_status_reads;
    unsigned rx_security_policy_writes,rx_fifo_writes;
    unsigned rx_mac_writes,rx_mac_reads;
    unsigned dhcp_mac_writes,dhcp_mac_reads;
    uint64_t mac_beacon_generation;
    uint64_t station_authorized_at;
    unsigned rf_grant_writes,rf_scan_enables;
    uint32_t rf_grant;
    unsigned station_posts,eapol_stop,auth_device_logs,auth_stop_logs;
    unsigned auth_ring_logs,auth_filter_logs;
    bool backlog_injected;
    bool leave_rx_injected;
    unsigned syn_report_tag;
    unsigned discover_report_tag,request_report_tag,arp_report_tag,dns_report_tag;
    struct bu_auth_trace auth_trace;
    struct bu_ccx_report auth_report,syn_report;
    struct bu_tx_observation desktop_request,desktop_request_retry;
    uint8_t first_request[300];
    enum bu_station_cut cut;
    unsigned cut_logs;
    unsigned trace_logs,trace_reads;
    bool startup_drained;
    bool rx_security_rcr_reloaded,rx_security_cr_restored,rx_dma_written;
    bool rx_queue_mapped,rx_llt_requested,rx_filters_written,rx_security_written,rx_depth_event;
    enum bu_firmware_fault fault;
} bu_model;

static uint32_t bu_model_read(unsigned reg,unsigned width) {
    uint32_t value=0;
    for(unsigned i=0;i<width;i++)value|=(uint32_t)bu_model.reg[reg+i]<<(8*i);
    return value;
}
static bool bu_model_preserves_dma(void) {
    return bu_model.cut==BU_CUT_DMA_PRESERVE || bu_model.cut==BU_STATION_PRESERVE || bu_model.cut==BU_STATION_IP;
}
static bool bu_model_preserved_station(void) {
    return bu_model.cut==BU_STATION_PRESERVE || bu_model.cut==BU_STATION_IP;
}
static unsigned bu_model_command_cr(void) {
    return bu_model_preserves_dma()?0xbf:0x9f;
}
static bool bu_model_cut_pending(void) {
    return bu_model.fault==BU_STA_CUT_PENDING || bu_model.fault==BU_STA_PRESERVE_PENDING ||
        bu_model.fault==BU_STA_ASSOC_PRESERVE_CONTROL_PENDING;
}
static bool bu_model_auth_pending(void) {
    return bu_model.fault==BU_STA_AUTH_PENDING || bu_model.fault==BU_STA_ASSOC_PRESERVE_AUTH_PENDING;
}
static bool bu_model_bad_mic(void) {
    return bu_model.fault==BU_STA_BAD_MIC || bu_model.fault==BU_STA_ASSOC_PRESERVE_BAD_MIC;
}
static bool bu_model_trace_rebased(unsigned phase) {
    enum bu_firmware_fault fault=bu_model.fault;
    if(fault>=BU_STA_TRACE_RESTORE && fault<=BU_STA_TRACE_DMA)
        return phase>=1u+(unsigned)(fault-BU_STA_TRACE_RESTORE);
    return fault>=BU_STA_BITS_RESET0 && fault<=BU_STA_BITS_RESET5 &&
        phase>=3u+(unsigned)(fault-BU_STA_BITS_RESET0);
}
static unsigned bu_model_trace_count(void) {
    return bu_model.cut==BU_CUT_DMA_BITS?7:bu_rx_trace_dma(bu_model.cut)?4:0;
}
static bool bu_model_cold_board(void) {
    return bu_model.fault==BU_FW_COLD_LATCH || bu_model.fault>=BU_BOARD_OK;
}
static void bu_model_store(unsigned reg,unsigned width,uint32_t value) {
    for(unsigned i=0;i<width;i++)bu_model.reg[reg+i]=(uint8_t)(value>>(8*i));
}

static void bu_model_command(struct xhci_device *d) {
    unsigned idx=(xhci.command_enqueue+XHCI_TRB_COUNT-2)%(XHCI_TRB_COUNT-1);
    const struct xhci_trb *command=&xhci.command_ring[idx];
    unsigned type=(command->control>>10)&63;
    assert(command->control>>24==4);
    if(type==XHCI_TRB_TYPE_CONFIGURE_ENDPOINT) {
        static const unsigned station_order[]={BU_OUT_DCI,BU_EAPOL_DCI,BU_RX_DCI};
        static const unsigned passive_order[]={BU_OUT_DCI,BU_RX_DCI};
        bool station=bu_model.fault>=BU_STA_OK;
        unsigned count=station?sizeof station_order/sizeof *station_order:sizeof passive_order/sizeof *passive_order;
        const unsigned *dci_order=station?station_order:passive_order;
        assert(bu_model.configure<count);
        unsigned dci=dci_order[bu_model.configure++];
        assert(context_read32(d->input_context,0,1)==(1u|(1u<<dci)));
        assert(context_read32(d->input_context,1,0)>>27==(station && bu_model.configure>1?12:10));
        assert(context_read32(d->input_context,dci+1,1)==(6u|((dci==BU_RX_DCI?6u:2u)<<3)|(512u<<16)));
        uint64_t ring=context_read32(d->input_context,dci+1,2) |
                      (uint64_t)context_read32(d->input_context,dci+1,3)<<32;
        assert((ring&4095)==1);
        if(dci==BU_RX_DCI) {
            assert(bu_model.configure==count && !bu_model.channel_writes && !bu_model_read(BU_CR,1));
            assert(bu_model.cursor==bu_model.ring && bu_out_dequeue(d)==bu_model.ring &&
                   !bu_model.ddma && bu_model_read(BU_TXPAUSE,1)==0xff);
            assert(context_read32(d->input_context,dci+1,4)==0);
            bu_model.rx_ring=bu_model.rx_cursor=ring;
            context_write32(d->output_context,dci,1,0x02000036);
            context_write32(d->output_context,dci,4,bu_model.fault==BU_RX_EP_AVG_DRIFT?32768:0);
            context_write32(d->output_context,dci,0,1);
            context_write32(d->output_context,dci,2,(uint32_t)ring);
            context_write32(d->output_context,dci,3,ring>>32);
        } else {
            if(dci==BU_EAPOL_DCI) {
                assert(station && !bu_model.rx_posts && !bu_model.channel_writes && !bu_model_read(BU_CR,1));
                bu_model.eapol_cursor=ring;
            } else bu_model.ring=bu_model.cursor=ring;
            unsigned average=station && dci==BU_OUT_DCI?0:BU_BLOCK_BYTES+BU_DESC_BYTES;
            assert(context_read32(d->input_context,dci+1,4)==average);
            context_write32(d->output_context,0,0,dci<<27);
            context_write32(d->output_context,dci,0,1);
            context_write32(d->output_context,dci,1,0x02000016);
            context_write32(d->output_context,dci,2,(uint32_t)ring);
            context_write32(d->output_context,dci,3,ring>>32);
            context_write32(d->output_context,dci,4,average);
        }
    } else {
        unsigned dci=(command->control>>16)&31;
        uint64_t cursor;
        assert(type==XHCI_TRB_TYPE_STOP_ENDPOINT);
        if(dci==BU_RX_DCI) {
            assert(!bu_model.rx_stops++ && !bu_model_read(BU_CR,1));
            cursor=bu_model.rx_cursor+(bu_model.fault==BU_RX_BAD_STOP?80:0);
        } else if(dci==BU_EAPOL_DCI) {
            assert(bu_model.fault>=BU_STA_OK && !bu_model.eapol_stop++ && !bu_model_read(BU_CR,1));
            cursor=bu_model.eapol_cursor;
        } else {
            assert(dci==BU_OUT_DCI && !bu_model.stop++);
            cursor=bu_model.cursor;
            if(bu_model.fault==BU_FW_BAD_STOP || bu_model.fault==BU_BOARD_BAD_STOP)cursor+=32;
        }
        context_write32(d->output_context,dci,0,3);
        context_write32(d->output_context,dci,2,(uint32_t)cursor);
        context_write32(d->output_context,dci,3,cursor>>32);
    }
    uint64_t pointer=xhci.command_ring_phys+idx*16;
    xhci.event_ring[xhci.event_dequeue]=(struct xhci_trb){.parameter_low=(uint32_t)pointer,
        .parameter_high=pointer>>32,.status=1u<<24,.control=(33u<<10)|(4u<<24)|xhci.event_cycle};
    if(type==XHCI_TRB_TYPE_STOP_ENDPOINT && ((command->control>>16)&31)==BU_OUT_DCI &&
       bu_model_cut_pending()) {
        assert(d->bulk_pending && d->bulk_dci==BU_OUT_DCI);
        unsigned next=xhci.event_dequeue+1;
        struct xhci_trb completed=xhci.event_ring[xhci.event_dequeue];
        if(next==XHCI_EVENT_TRB_COUNT){next=0;completed.control^=1;}
        xhci.event_ring[next]=completed;
        xhci.event_ring[xhci.event_dequeue]=(struct xhci_trb){
            .parameter_low=(uint32_t)d->bulk_trb,.parameter_high=d->bulk_trb>>32,
            .status=(26u<<24)|80u,.control=(32u<<10)|(4u<<24)|(BU_OUT_DCI<<16)|xhci.event_cycle};
    }
}

static unsigned bu_model_block_size(unsigned index) {
    unsigned end=index<3?11216:161176;
    return end-bu_model.written>4096?4096:end-bu_model.written;
}

static void bu_model_receive_event(bool closing,unsigned ahead);

static void bu_model_bulk(struct xhci_device *d) {
    bool passive=bu_model.fault>=BU_RX_OK;
    unsigned endpoints=bu_model.fault>=BU_STA_OK?3u:passive?2u:1u;
    assert(bu_model.configure==endpoints && !bu_model.stop && bu_model.posted==bu_model.ddma);
    if(passive)assert(bu_rx_owner && bu_model.rx_posts==4 && bu_model_read(BU_TXPAUSE,1)==0xff);
    assert(bu_model_read(0x100,2)==0x105 && !(bu_model_read(0x550,1)&8) &&
           (bu_model_read(0x80,1)&1) && !(bu_model_read(3,1)&4) && !(bu_model_read(0x1d,1)&1));
    assert(bu_model_read(0xec,4)==0x18000004u);
    if(bu_model.fault==BU_FW_FLASH)assert(bu_model_read(0x40,4)==0x0204 && !(bu_model_read(0x80,4)&(1u<<20)));
    assert(d->bulk_pending && d->bulk_dci==10 && d->bulk_trb==(bu_model.cursor&~1ull));
    const struct xhci_trb *trb=(const void *)(uintptr_t)d->bulk_trb;
    unsigned count=bu_model_block_size(bu_model.posted),padded=count+((count+48)%512==0);
    bu_model.packet=trb->parameter_low|(uint64_t)trb->parameter_high<<32;
    assert((bu_model.packet&0xffff)+trb->status<=0x10000 && trb->status==padded+48);
    const uint8_t *packet=(const void *)(uintptr_t)bu_model.packet;
    uint8_t header[48]={padded,padded>>8,0x30,0x04,0,0x10};
    uint16_t checksum=(uint16_t)padded^0x0430u^0x1000u;
    header[28]=checksum;header[29]=checksum>>8;
    assert(!memcmp(packet,header,sizeof header));
    assert(!memcmp(packet+48,bu_model.image+64+bu_model.written,count));
    if(padded>count)assert(!packet[48+count]);
    bu_model.posted++;
    if(bu_model.fault==BU_FW_MISSING)return;
    bu_model.cursor+=16;
    unsigned cc=bu_model.fault==BU_FW_SHORT || bu_model.fault==BU_RX_EARLY_FW_SHORT?13:1;
    bool early=bu_model.posted==1 &&
        (bu_model.fault==BU_RX_EARLY_VALID || bu_model.fault==BU_RX_EARLY_STALE);
    if(early)bu_model_receive_event(true,0);
    unsigned index=xhci.event_dequeue+early;
    bool cycle=xhci.event_cycle;
    if(index==XHCI_EVENT_TRB_COUNT){index=0;cycle=!cycle;}
    xhci.event_ring[index]=(struct xhci_trb){
        .parameter_low=(uint32_t)d->bulk_trb,.parameter_high=d->bulk_trb>>32,
        .status=(cc<<24)|(cc==13?1:0),.control=(32u<<10)|(4u<<24)|(10u<<16)|cycle};
    bu_model_store(0x204,2,0x8000);
}

static void bu_model_h2c(struct xhci_device *d) {
    /* Expected framing from the Linux USB capture. */
    static const uint8_t expected[3][80]={
        {[0]=0x20,[5]=0x13,[28]=0x20,[29]=0x13,[48]=1,[49]=0xff,[50]=0x0d,[52]=0x0c,[58]=0x30},
        {[0]=0x20,[5]=0x13,[28]=0x20,[29]=0x13,[48]=1,[49]=0xff,[50]=0x11,[52]=0x10,
         [54]=1,[56]=3,[57]=2,[58]=3,[59]=0x33},
        {[0]=0x20,[5]=0x13,[28]=0x20,[29]=0x13,[48]=1,[49]=0xff,[50]=0x11,[52]=0x10,
         [54]=2,[56]=3,[57]=2,[58]=3,[59]=0x33},
    };
    unsigned seq=bu_model.h2c_posts++;
    unsigned endpoints=bu_model.fault>=BU_STA_OK?3u:2u;
    assert(seq<(endpoints==3?3u:2u) && bu_model.ddma==40 && bu_model.configure==endpoints && bu_model.h2c_setup==6);
    assert(d->bulk_pending);
    uint32_t wp=bu_model_read(BU_H2C_WP,4);
    if(seq==2) {
        assert(bu_rx_owner && bu_rx_owner->posted-bu_rx_owner->completed==4);
        enum bu_station_cut cut=bu_model.cut>=BU_CUT_DMA_BITS?BU_CUT_DMA:bu_model.cut;
        unsigned cr=!cut?0x9f:cut<BU_CUT_DMA?0x9a:cut<BU_CUT_SCAN_ENABLE?0xbf:0xff;
        uint32_t grant=cut<BU_CUT_SCAN_ENABLE?0xdf03:cut<BU_CUT_GRANT?0xdd03:0x7703;
        assert(bu_model_read(BU_CR,1)==cr && bu_model.rf_grant==grant);
        assert(bu_model_read(BU_TXPAUSE,1)==(cut==BU_CUT_UNPAUSE?0:0xff));
        assert(bu_model.rx_samples==(cut>=BU_CUT_BEACON?20u:0u));
        assert(bu_model.rx_security_written==(cut>=BU_CUT_SECURITY));
        assert(bu_model.rx_dma_written==(cut>=BU_CUT_DMA && !bu_model_preserves_dma()));
        assert(bu_model.rx_fifo_writes==(cut>=BU_CUT_FIFO?3u:0u));
        assert(bu_model.rf_scan_enables==(cut>=BU_CUT_SCAN_ENABLE));
        assert(bu_model_read(BU_STA_MAC,4)==(cut>=BU_CUT_MAC?rtl_cu_le32(hs_spa):0));
        assert(bu_model_read(BU_STA_BSSID,4)==(cut>=BU_CUT_BSSID?rtl_cu_le32(hs_aa):0));
        uint32_t expected=BU_H2C_START+(bu_model_trace_rebased(6)?0:64);
        assert(d->bulk_trb==bu_model.ring-1+42*sizeof(struct xhci_trb) && wp==expected);
        assert(bu_model_read(BU_H2C_RP,4)==wp);
    } else {
        assert(bu_model.rx_posts==4 && bu_model_read(BU_CR,1)==bu_model_command_cr() &&
            bu_model_read(BU_TXPAUSE,1)==0xff);
    }
    assert(bu_model.h2c_status_writes==1 && bu_model.h2c_status_reads==2 &&
           bu_model_read(BU_H2C_INFO,1)==0x09 && bu_model_read(BU_H2C_TAIL,4)==0x3fe00);
    assert(d->bulk_trb==(bu_model.cursor&~1ull) && bu_out_dequeue(d)==bu_model.ring);
    const struct xhci_trb *trb=(const void *)(uintptr_t)d->bulk_trb;
    uint64_t phys=trb->parameter_low|(uint64_t)trb->parameter_high<<32;
    assert(trb->status==80 && trb->control==0x421 && (phys&0xffff)+80<=0x10000);
    assert(!memcmp((const void *)(uintptr_t)phys,expected[seq],sizeof expected[seq]));
    if(bu_model.fault==BU_H2C_OUT_MISSING ||
       (seq==2 && (bu_model.fault==BU_STA_CONTROL_PENDING || bu_model_cut_pending()))) {
        test_time_step=10000;
        return;
    }
    uint64_t ptr=d->bulk_trb;
    if(bu_model.fault==BU_H2C_OUT_WRONG_TRB) {
        ptr-=16;
        test_time_step=10000;
    } else bu_model.cursor+=16;
    unsigned cc=bu_model.fault==BU_H2C_OUT_SHORT?13:1;
    xhci.event_ring[xhci.event_dequeue]=(struct xhci_trb){
        .parameter_low=(uint32_t)ptr,.parameter_high=ptr>>32,
        .status=(cc<<24)|(cc==13?1:0),.control=(32u<<10)|(4u<<24)|(10u<<16)|xhci.event_cycle};
    if(cc==1 && ptr==d->bulk_trb) {
        bu_model_store(BU_H2C_WP,4,wp+32);
        if(bu_model.fault!=BU_H2C_UNDRAINED &&
           !(seq==2 && (bu_model.fault==BU_STA_CONTROL_UNDRAINED || bu_model.fault==BU_STA_CUT_UNDRAINED)))
            bu_model_store(BU_H2C_RP,4,wp+32);
        if(seq==1 && bu_model.fault==BU_STA_OUT_AVG_DRIFT)
            context_write32(d->output_context,BU_OUT_DCI,4,BU_BLOCK_BYTES+BU_DESC_BYTES);
    }
}

static void bu_model_out_log(const char *fmt) {
    if(strstr(fmt,"rtl8822bu-auth-rx-ring:"))bu_model.auth_ring_logs++;
    if(strstr(fmt,"rtl8822bu-auth-rx-filters:"))bu_model.auth_filter_logs++;
    if(strstr(fmt,"rtl8822bu-auth-report:")) {
        bu_model.auth_trace=bu_rx_owner->station->auth_trace;
        bu_model.auth_report=bu_rx_owner->station->auth_report;
    }
    if(strstr(fmt,"rtl8822bu-syn-radio:"))bu_model.syn_report=bu_rx_owner->station->syn_tx.radio;
    if(strstr(fmt,"rtl8822bu-desktop-link:")) {
        bu_model.desktop_request=bu_rx_owner->station->request_tx;
        bu_model.desktop_request_retry=bu_rx_owner->station->request_retry_tx;
    }
    if(strstr(fmt,"rtl8822bu-h2c-drain:"))bu_model.startup_drained=true;
    if(strstr(fmt,"rtl8822bu-h2c-trace:")) {
        assert(bu_model.trace_logs<bu_model_trace_count() && bu_model.trace_reads==2*(bu_model.trace_logs+1));
        bu_model.trace_logs++;
    }
    if(strstr(fmt,"rtl8822bu-station-cut:"))bu_model.cut_logs++;
    if(strstr(fmt,"rtl8822bu-auth-device:"))bu_model.auth_device_logs++;
    if(strstr(fmt,"rtl8822bu-auth-stop:"))bu_model.auth_stop_logs++;
    if(!strncmp(fmt,"rtl8822bu-out-state:",20))bu_model.out_state_logs++;
    if(!strncmp(fmt,"rtl8822bu-out-event:",20))bu_model.out_event_logs++;
    if(!strncmp(fmt,"rtl8822bu-h2c-out-device:",25))bu_model.out_device_logs++;
}

static void bu_model_receive_completion(bool closing);
static void bu_model_station_receive(unsigned kind,unsigned ahead);

static void bu_model_control(void) {
    struct xhci_device *d=device_by_slot(4);
    assert(d && strict_control.device==d);
    const struct xhci_trb *setup=(const void *)(uintptr_t)strict_control.setup;
    unsigned reg=setup->parameter_low>>16,width=setup->parameter_high>>16;
    unsigned security_cr=bu_model_preserves_dma()?0x06bf:0x069a;
    bool in=strict_control.data_in;
    bool closing=false,dhcp_beacon=false;
    assert((setup->parameter_low&0xffff)==(in?0x05c0:0x0540) && !(setup->parameter_high&0xffff));
    assert((width==1 || width==2 || width==4) && reg+width<=sizeof bu_model.reg);
    if(bu_model.echo_expected) {
        assert(!in && reg==0x4e0 && width==1 && d->descriptor_buffer[0]==bu_model.echo);
        bu_model.echo_expected=false;bu_model.echoes++;
    } else if(in) {
        unsigned cr=bu_model_read(BU_CR,1);
        if(bu_model.startup_drained && bu_model.trace_logs<bu_model_trace_count() &&
           (reg==BU_H2C_WP || reg==BU_H2C_RP)) {
            static const uint16_t dma_cr[]={0x049f,0x049a,0x069a,0x06bf};
            static const uint16_t split_cr[]={0x049f,0x049a,0x069a,0x069b,0x069f,0x06bf,0x06bf};
            static const uint16_t preserve_cr[]={0x04bf,0x04bf,0x06bf,0x06bf};
            const uint16_t *expected_cr=bu_model.cut==BU_CUT_DMA_BITS?split_cr:
                bu_model_preserves_dma()?preserve_cr:dma_cr;
            unsigned phase=bu_model.trace_logs;
            uint32_t expected=BU_H2C_START+(bu_model_trace_rebased(phase)?0:64);
            if(bu_model.fault==BU_STA_TRACE_INVALID && phase==3)expected=BU_H2C_END;
            assert(width==4 && reg==(bu_model.trace_reads++%2?BU_H2C_RP:BU_H2C_WP));
            assert(bu_model_read(reg,4)==expected && bu_model_read(BU_CR,2)==expected_cr[phase]);
            assert(bu_rx_owner && bu_rx_owner->posted-bu_rx_owner->completed==4);
            assert(bu_model_read(BU_TXPAUSE,1)==0xff && !bu_model.rx_fifo_writes && !bu_model.rf_scan_enables);
        }
        if(reg==BU_CR && width==1 && cr==0x9f && bu_model.h2c_posts==2 &&
           (bu_model.fault==BU_STA_QUEUE_BUSY || bu_model.fault==BU_STA_QUEUE_INVALID)) {
            uint32_t cursor=bu_model.fault==BU_STA_QUEUE_INVALID?BU_H2C_END:BU_H2C_START;
            bu_model_store(BU_H2C_WP,4,cursor+(bu_model.fault==BU_STA_QUEUE_BUSY?32u:0u));
            bu_model_store(BU_H2C_RP,4,cursor);
        }
        if(reg==BU_H2C_STATUS) {
            assert(cr==bu_model_command_cr() && width==4 && bu_model_read(BU_TXPAUSE,1)==0xff);
            bu_model.h2c_status_reads++;
            bu_model_store(reg,width,0xeaeaeaea);
        }
        if(bu_rx_owner && cr==0xff && (reg==0xfcc || bu_model.rx_samples%10)) {
            static const unsigned registers[]={0xfcc,0xf08,0xf04,0xf14,0xf10,0xf0c,0x284,0x288,0x28c,0x2b0};
            unsigned i=bu_model.rx_samples++;
            assert(i<20 && reg==registers[i%10] && width==4 &&
                bu_model_read(BU_CR,2)==0x06ff && bu_model_read(BU_RX_SECCFG,2)==0x31cf &&
                bu_model_read(BU_TXPAUSE,1)==0xff && bu_model_read(0x11c,4)==0x5eff &&
                bu_model_read(0x10c,2)==0xf5a1 && bu_model_read(0x280,4)==0x2003);
            assert(bu_model.rx_posts>=4);
            uint32_t observed=i%20>=10?0x000b0005:0x00020003;
            if(bu_model.fault>=BU_RX_DEPTH_OK && i%10>=6)observed=reg==0x284?0x20000:0;
            bu_model_store(reg,width,observed);
            closing=(i==10 && bu_model.fault==BU_RX_CLOSING) || (i==0 && bu_model.fault==BU_RX_DEPTH_TRANSITION);
        }
        if(bu_model.rx_llt_requested && reg==BU_RX_LLT && width==4)bu_model.rx_llt_polls++;
        if(reg==0x11c && cr==0xbf && bu_model.fault==BU_RX_FIFO_BOUNDARY_DRIFT)
            bu_model_store(reg,width,0x6000);
#ifdef SRVROS_RTL8188CU_IP_TEST
        if(reg==BU_RX_MAC_REPORT+3 && bu_station_desktop_fixture && bu_ip.live &&
           !bu_ip.request_ordinal && bu_model.mac_beacon_generation!=bu_ip.generation) {
            assert(bu_ip.dhcp_mac[BU_MAC_REQUEST].attempted && bu_ip.queued==1);
            bu_model.mac_beacon_generation=bu_ip.generation;
            dhcp_beacon=true;
        }
#endif
        if(reg==BU_RX_MAC_REPORT && !bu_model_read(BU_TXPAUSE,1)) {
            unsigned count=bu_model.dhcp_mac_reads++;
            assert(width==4 && cr==0xff && bu_rx_owner->station->desktop &&
                   bu_model.dhcp_mac_writes==5*(count/4)+count%4+1);
            bu_model_store(reg,2,0x2200+count);
        } else if(reg==BU_RX_MAC_REPORT) {
            unsigned count=bu_model.rx_mac_reads++;
            assert(count<8 && width==4 && cr==0xff && bu_model_read(BU_TXPAUSE,1)==0xff);
            if(bu_model.fault==BU_RX_MAC_SELECTOR_DRIFT)
                assert(bu_model.rx_mac_writes==2*count+1);
            else
                assert(bu_model.rx_mac_writes==5*(count/4)+count%4+1);
            bu_model_store(reg,2,0x1200+count);
        }
        memcpy(d->descriptor_buffer,bu_model.reg+reg,width);
        if(reg==BU_RX_MAC_REPORT && bu_model.fault==BU_RX_MAC_SELECTOR_DRIFT)
            d->descriptor_buffer[3]^=0x10;
    } else {
        bu_model.register_writes++;
        uint32_t value=0;
        for(unsigned i=0;i<width;i++)value|=(uint32_t)d->descriptor_buffer[i]<<(8*i);
        if(reg==BU_TXPAUSE && bu_model.fault>=BU_STA_OK && !value) {
            assert(bu_model_read(BU_CR,1)==0xff && bu_model.rf_grant==0x7703 && width==1);
            if(bu_model.fault==BU_STA_QUEUE_REBASED) {
                assert(bu_model_read(BU_H2C_WP,4)==BU_H2C_START+96);
                assert(bu_model_read(BU_H2C_RP,4)==BU_H2C_START+96);
                bu_model_store(BU_H2C_WP,4,BU_H2C_START);
                bu_model_store(BU_H2C_RP,4,BU_H2C_START);
            }
        } else if(reg==BU_TXPAUSE) {
            uint32_t cr=bu_model_read(BU_CR,1);
            bool desktop_pause=bu_rx_owner && bu_rx_owner->station && bu_rx_owner->station->desktop &&
                cr==BU_RX_SCAN_CR && bu_model.rf_grant==0x7703;
            assert(bu_model.fault>=BU_PHY_OK && value==0xff && (!cr || desktop_pause));
            if(!bu_model.pause_writes)
                assert(bu_model.feature_acks==(bu_model.fault>=BU_RX_OK?0u:1u));
            else
                assert(bu_model.fault==BU_RX_PAUSE_RESET || bu_model.fault==BU_RX_PAUSE_REFUSED ||
                    bu_model.fault>=BU_STA_OK);
            bu_model.pause_writes++;
            if(bu_model.fault==BU_RX_PAUSE_REFUSED && bu_model.pause_writes>1)value=0;
            bu_model.phy_started=true;
        }
        if(reg==BU_RX_MAC_REPORT+3 && !bu_model_read(BU_TXPAUSE,1)) {
            static const uint8_t expected[]={0x32,0x02,0x62,0xa2,0x56};
            unsigned count=bu_model.dhcp_mac_writes++;
            assert(width==1 && bu_rx_owner->station->desktop && value==expected[count%5]);
        } else if(reg==BU_RX_MAC_REPORT+3) {
            static const uint8_t expected[]={0x32,0x02,0x42,0x12,0x56};
            unsigned count=bu_model.rx_mac_writes++;
            assert(count<10 && width==1 && !(value&8) && bu_model_read(BU_CR,1)==0xff &&
                   bu_model_read(BU_TXPAUSE,1)==0xff && bu_model.rx_posts>=4);
            unsigned step=count%5;
            if(bu_model.fault==BU_RX_MAC_SELECTOR_DRIFT)step=count%2?4:0;
            assert(value==expected[step]);
            if(bu_model.fault==BU_RX_MAC_RESTORE_DRIFT && step==4)value^=0x10;
        }
        if(reg==2 && (value&3))assert(bu_model.phy_started && (value&3)==3);
        if(reg==0x1f && (value&7))assert(bu_model.phy_started && (value&7)==7);
        if(reg==0xec)assert(value==0x18000004u || (bu_model.phy_started && value==0x1f000004u));
        if(bu_model.phy_started && bu_model.phy_writes<BU_PHY_ROWS && (bu_model.phy_writes || reg==0x29)) {
            const uint8_t *row=bu_model.phy+BU_PHY_ROW_BYTES*bu_model.phy_writes;
            uint32_t expected=0;
            for(unsigned i=0;i<4;i++)expected|=(uint32_t)row[3+i]<<(8*i);
            assert(reg==(unsigned)(row[0]|row[1]<<8) && width==row[2] && value==expected);
            assert(!bu_model_read(BU_CR,1) && bu_model_read(BU_TXPAUSE,1)==0xff &&
                (bu_model_read(2,1)&3)==3 && (bu_model_read(0x1f,1)&7)==7 &&
                (bu_model_read(BU_WLRF1,4)&BU_WLRF1_BBRF)==BU_WLRF1_BBRF);
            if(bu_model.phy_writes==2333)assert(bu_model.phy_delays==1);
            if(bu_model.phy_writes==2696)assert(bu_model.phy_delays==2);
            bu_model.phy_writes++;
        }
        if(reg==BU_CR) {
            unsigned previous=bu_model_read(BU_CR,1);
            bool rebase=(bu_model.fault==BU_STA_TRACE_RESTORE && width==1 && value==0x9a) ||
                (bu_model.fault==BU_STA_TRACE_SECURITY && width==2 && value==0x069a) ||
                ((bu_model.fault==BU_STA_TRACE_DMA || bu_model.fault==BU_STA_TRACE_INVALID) && width==1 && value==0xbf) ||
                (bu_model.fault==BU_STA_BITS_RESET0 && width==1 && previous==0x9a && value==0x9b) ||
                (bu_model.fault==BU_STA_BITS_RESET2 && width==1 && previous==0x9b && value==0x9f) ||
                (bu_model.fault==BU_STA_BITS_RESET5 && width==1 && previous==0x9f && value==0xbf);
            if(rebase) {
                uint32_t cursor=bu_model.fault==BU_STA_TRACE_INVALID?BU_H2C_END:BU_H2C_START;
                bu_model_store(BU_H2C_WP,4,cursor);
                bu_model_store(BU_H2C_RP,4,cursor);
            }
            if(width==2) {
                assert(!bu_model.rx_security_written && bu_model.h2c_posts==
                    (bu_model.fault>=BU_STA_OK && !bu_model.cut?3u:2u) &&
                    !bu_model_preserves_dma() && bu_model_read(BU_CR,2)==0x049a && value==0x069a &&
                    bu_model_read(BU_TXPAUSE,1)==0xff &&
                    !bu_model.rx_samples && bu_model.rx_posts==4 && bu_rx_owner);
                bu_model.rx_security_written=true;
            } else if(value==bu_model_command_cr() && previous==0) {
                assert(bu_model.rx_queue_mapped && !bu_model.rx_page_writes &&
                    bu_model_read(BU_TXPAUSE,1)==0xff && !bu_model.h2c_setup && bu_model.rx_posts==4);
            } else if(bu_model.cut==BU_CUT_DMA_BITS && (value==0x9b || value==0x9f)) {
                assert(bu_model.rx_security_rcr_reloaded && (previous^value)==(value==0x9b?1u:4u));
            } else if(value==0xbf) {
                unsigned low=bu_model.cut==BU_CUT_DMA_BITS?0x9f:0x9a;
                assert(!bu_model.rx_dma_written && bu_model.rx_security_rcr_reloaded &&
                    bu_model_read(BU_CR,2)==(0x0600|low) && bu_model_read(BU_RX_SECCFG,2)==0x31cf &&
                    bu_model_read(BU_TXPAUSE,1)==0xff && !bu_model.rx_samples &&
                    bu_model.rx_posts==4 && bu_rx_owner && !bu_model_preserves_dma());
                bu_model.rx_dma_written=true;
            } else if(value==0xff) {
                assert(previous==0xbf && bu_model.rx_fifo_writes==3 && bu_model.rf_grant_writes==1 &&
                    bu_model.rf_grant==0xdd03 && bu_model_read(BU_TXPAUSE,1)==0xff &&
                    bu_model.rx_posts==4 && !bu_model.rf_scan_enables++);
            } else if(value==0x9a && previous==0x9f) {
                assert(bu_model.h2c_setup==6 && bu_model.rx_posts==4);
                if(bu_model.fault==BU_H2C_RESTORE_DRIFT)value=0x9f;
            } else assert(value==0 || value==5);
        }
        bool dma_ready=bu_model.rx_dma_written || (bu_model_preserved_station() && bu_model.h2c_posts==3);
        if(dma_ready &&
           ((reg==0x10c && width==1) || reg==0x283 || reg==0x280)) {
            static const unsigned registers[]={0x10c,0x283,0x280};
            static const unsigned widths[]={1,1,2};
            static const unsigned control[]={0xa1,0,0x2003};
            static const unsigned original[]={0xa1,0x80,0x1234};
            unsigned i=bu_model.rx_fifo_writes++;
            assert(i<6 && reg==registers[i%3] && width==widths[i%3] &&
                   bu_model_read(BU_TXPAUSE,1)==0xff);
            if(!bu_model_read(BU_CR,1)) {
                assert(i>=3 && bu_model.rx_stops==1 && value==original[i%3]);
                if(reg==0x280 && bu_model.fault==BU_RX_FIFO_RESTORE_DRIFT)value^=1;
            } else assert(i<3 && value==control[i] && bu_model.rx_posts==4 && !bu_model.rx_samples);
        }
        if(reg==BU_RX_SECCFG) {
            unsigned i=bu_model.rx_security_policy_writes++;
            assert(i<2 && width==2 && bu_model.rx_security_written);
            if(!i) {
                assert(value==0x31cf && bu_model_read(BU_CR,2)==security_cr &&
                      bu_model_read(BU_TXPAUSE,1)==0xff && !bu_model.rx_security_rcr_reloaded);
                if(bu_model.fault==BU_RX_SEC_SETUP_DRIFT)value=0x3100;
            } else {
                assert(value==0x3100 && bu_model_read(BU_CR,1)==0 && bu_model.rx_stops==1 &&
                       bu_model.rx_security_cr_restored);
                if(bu_model.fault==BU_RX_SEC_RESTORE_DRIFT)value=0x31cf;
            }
        }
        if(reg==BU_CR+1 && bu_model_preserves_dma() && bu_model.h2c_posts==2 &&
           !bu_model.rx_security_written) {
            assert(width==1 && value==6 && bu_model_read(BU_CR,2)==0x04bf);
            assert(bu_model_read(BU_TXPAUSE,1)==0xff && bu_rx_owner && bu_model.rx_posts==4);
            bu_model.rx_security_written=true;
        } else if(reg==BU_CR+1 && bu_model.rx_security_written && !bu_model.rx_security_cr_restored) {
            assert(width==1 && value==4 && !bu_model_read(BU_CR,1) && bu_model.rx_stops==1);
            bu_model.rx_security_cr_restored=true;
        }
        if(reg==BU_H2C_STATUS && bu_model_read(BU_CR,1)==bu_model_command_cr()) {
            assert(width==4 && value==0x80000000u && bu_model.rx_queue_mapped &&
                !bu_model.rx_page_writes && !bu_model.h2c_status_writes++ && bu_model.h2c_status_reads==1);
        }
        if(bu_model_read(BU_CR,1)==bu_model_command_cr() &&
           (reg==0x244 || reg==0x24c || reg==0x248 || reg==0x254 || (reg==0x20d && (value&0x80)))) {
            static const unsigned registers[]={0x244,0x24c,0x248,0x254,0x254,0x20d};
            static const unsigned values[]={0x3fa00,0x3fa00,0x3fe00,0x09,0x0d,0x82};
            unsigned i=bu_model.h2c_setup++;
            assert(i<6 && reg==registers[i] && width==(i<3?4:1) && value==values[i]);
            assert(bu_model.h2c_status_writes==1 && bu_model.rx_llt_polls==1 && !bu_model.rx_filters_written);
            if(reg==BU_H2C_TAIL && bu_model.fault==BU_H2C_BAD_LIMIT)value^=0x80;
            if(i==5) {
                bu_model_store(BU_H2C_WP,4,BU_H2C_START);
                bu_model_store(BU_H2C_RP,4,BU_H2C_START+(bu_model.fault==BU_H2C_BAD_ENTRY?4:0));
                if(bu_model.fault!=BU_H2C_INIT_STUCK)bu_model_store(BU_H2C_INFO,1,0x09);
            }
        }
        if(bu_rx_owner && reg==0x10c && width==2) {
            assert(value==0xf5a0 && !bu_model_read(BU_CR,1) && !bu_model.rx_queue_mapped);
            bu_model.rx_queue_mapped=true;
        }
        if(bu_rx_owner && bu_model_read(BU_CR,1)==bu_model_command_cr() && reg>=0x230 && reg<=0x240) {
            static const unsigned pages[]={0x40,0x40,0x40,0,0x70b};
            unsigned i=bu_model.rx_page_writes++;
            assert(i<5 && reg==0x230+4*i && width==2 && value==pages[i]);
            assert(bu_model_read(BU_CR,1)==bu_model_command_cr() && bu_model_read(0x10c,2)==0xf5a1 &&
                   bu_model.h2c_status_writes==1 && bu_model.h2c_status_reads==2);
        }
        if(bu_rx_owner && bu_model_read(BU_CR,1)==bu_model_command_cr() && reg==BU_RX_LLT && (value&1)) {
            assert(width==1 && !bu_model.rx_llt_requested && bu_model.rx_page_writes==5 &&
                bu_model_read(0x11c,4)==0x5eff && bu_model_read(0x20b,1)==3 && (bu_model_read(0x20d,1)&2));
            bu_model.rx_llt_requested=true;
            if(bu_model.fault!=BU_RX_LLT_STUCK)value&=~1u;
        }
        if(bu_rx_owner && reg==0x608 && bu_model.rx_security_written) {
            assert(width==4 && value==0xf410400e && bu_model.rx_security_policy_writes==1 &&
                   bu_model_read(BU_CR,2)==security_cr && !bu_model.rx_security_rcr_reloaded);
            bu_model.rx_security_rcr_reloaded=true;
        } else if(bu_rx_owner && !bu_model.rx_security_written &&
                  bu_model_read(BU_CR,1)==bu_model_command_cr() && reg==0x608) {
            assert(width==4 && value==0xf410400e && bu_model.rx_llt_polls==1 && !(bu_model_read(BU_RX_LLT,1)&1) &&
                bu_model_read(0x6a0,4)==0xffffffffu && bu_model_read(0x6a4,2)==0xffff &&
                bu_model.h2c_setup==6 && bu_model_read(BU_H2C_INFO,1)==0x09);
            bu_model.rx_filters_written=true;
            if(bu_model.fault==BU_RX_FILTER_DRIFT)value^=8;
        }
        if(reg==3 && (value&4) && bu_model.fault==BU_FW_FLASH)
            assert(!(bu_model_read(0x80,4)&(1u<<20)) && !(bu_model_read(0x40,4)&(1u<<19)));
        if(reg==0x80 && width==1 && bu_model_read(0x80,4)==0x80600001 && !value) {
            assert(bu_model_cold_board() && !bu_model.latch_clears++);
            assert(!(bu_model_read(3,1)&4) && !(bu_model_read(0x1d,1)&1) && !bu_model_read(0x100,1) &&
                !(bu_model_read(0x1208,4)>>31) && bu_model_read(0xec,4)==0x18000004);
        }
        assert(reg<BU_EFUSE_LDO || reg>BU_EFUSE_LDO+3);
        bu_model_store(reg,width,value);
        if(reg==0xc90 || reg==0xe90) {
            unsigned rf_reg=value>>20,path=reg==0xe90;
            unsigned direct=(path?0x2c00:0x2800)+4*rf_reg;
            if(bu_model.fault>=BU_RX_OK && bu_model.phy_writes==BU_PHY_ROWS && rf_reg==0x18) {
                unsigned expected=bu_model.channel_writes<2?0x50da1:0xc0a;
                assert((value&BU_RF18_TUNE)==expected && path==bu_model.channel_writes%2);
                bu_model.channel_writes++;
                if(path && bu_model.fault==BU_RX_TUNE_FAIL)value^=1;
            }
            bu_model_store(direct,4,value&BU_RF_MASK);
        }
        if(reg==0x28 && bu_model.fault==BU_PHY_BAD_CRYSTAL && bu_model.phy_writes==BU_PHY_ROWS)
            bu_model_store(reg,width,value^2);
        if(reg==0x1f && !value && bu_model.phy_started && bu_model.fault==BU_PHY_STUCK_RF)
            bu_model_store(reg,width,7);
        if(reg==BU_EFUSE_CTRL) {
            static const uint8_t efuse[]={0x0e,0x29,0x81,0xef,0x2e,0x34,0x28,0x2f,0x3d,3,0xff,0xff};
            static const uint8_t station_efuse[]={0x0f,0x47,0xff,2,0x2f,0x48,6,7,8,9,10,0xff};
            unsigned address=bu_model.efuse_reads++;
            assert(bu_model.fault>=BU_BOARD_OK && bu_model.ddma==40 && width==4 &&
                address<BU_EFUSE_BYTES && value==(BU_EFUSE_READ_MODE|(address<<8)));
            assert(!bu_model_read(BU_CR,1) && !(bu_model_read(2,1)&3) &&
                !(bu_model_read(0x1f,1)&7) && !(bu_model_read(BU_WLRF1,4)&BU_WLRF1_BBRF));
            unsigned b=address<sizeof efuse?efuse[address]:0xff;
            if(bu_model.fault>=BU_STA_OK && address>=11 && address-11<sizeof station_efuse)
                b=station_efuse[address-11];
            if(address==9 && bu_model.fault==BU_BOARD_WRONG_RFE)b=5;
            if(bu_model.fault==BU_BOARD_WRONG_ADDR)value^=0x100;
            bu_model_store(reg,4,value|BU_EFUSE_READY|b);
        }
        if(reg==BU_FEATURE_MAILBOX && !value) {
            assert(bu_model.efuse_reads==BU_EFUSE_BYTES && !bu_model.feature_acks++);
            if(bu_model.fault==BU_BOARD_NO_ACK)bu_model_store(reg,1,BU_FEATURE_REPLY);
        }
        if(reg==5 && (value&1)) {
            bu_model_store(reg,1,value&~1u);
            bu_model_store(0x100,1,0);
        }
        if(reg==0x204)bu_model_store(reg,width,0);
        if(reg==0x1103 && bu_model.fault==BU_FW_PLATFORM_MCU)bu_model_store(0x80,2,0xc078);
        if(reg==0x1103 && (bu_model_cold_board() || bu_model.fault==BU_FW_COLD_DMA_BUSY))
            bu_model_store(0x80,4,0x80600001);
        if(reg==BU_RX_COEX_CTRL) {
            if(value==0x800f0038) {
                if(bu_model.fault==BU_RX_GRANT_LOST && bu_model.rx_samples==10 &&
                   bu_model_read(BU_CR,1)==0xff)bu_model.rf_grant=0xdf03;
                bu_model_store(BU_RX_COEX_READ,4,bu_model.rf_grant);
            }
            if(value==0xc00f0038 && bu_model.rx_fifo_writes>=3) {
                unsigned i=bu_model.rf_grant_writes++;
                unsigned cr=bu_model_read(BU_CR,1);
                uint32_t grant=bu_model_read(BU_RX_COEX_WRITE,4);
                bool station_tx=bu_model.fault>=BU_STA_OK && bu_model.fault!=BU_STA_OUT_AVG_DRIFT &&
                    (!bu_model.cut || bu_model.cut==BU_CUT_GRANT || bu_model.cut==BU_CUT_UNPAUSE ||
                     bu_model_preserved_station());
                bool desktop=bu_rx_owner && bu_rx_owner->station && bu_rx_owner->station->desktop;
                assert((desktop || i<(station_tx?3u:2u)) && bu_model_read(BU_TXPAUSE,1)==0xff);
                if(!i) {
                    assert(cr==0xbf && grant==0xdd03 && !bu_model.rf_scan_enables && !bu_model.rx_samples);
                    if(bu_model.fault!=BU_RX_GRANT_ADMIT_DRIFT)bu_model.rf_grant=grant;
                } else if(desktop && cr==0xff) {
                    assert(!bu_model.rx_stops && grant==(i&1?0x7703:0xdd03));
                    bu_model.rf_grant=grant;
                } else if(i==1 && station_tx) {
                    assert(cr==0xff && grant==0x7703 && bu_model.rx_stops==0);
                    bu_model.rf_grant=grant;
                } else {
                    assert(!cr && bu_model.rx_stops==1 && grant==0xdf03);
                    if(bu_model.fault!=BU_RX_GRANT_RESTORE_DRIFT)bu_model.rf_grant=grant;
                }
            } else if(value==0xc00f0038 && bu_model.fault!=BU_FW_NOT_READY) {
                assert(bu_model.ddma==40 && bu_model.written==161176 && (bu_model_read(3,1)&4));
                bu_model_store(0x80,2,0xc078);
                bu_model_store(BU_CR+1,1,4);
                if(bu_model.fault==BU_RX_PAUSE_RESET || bu_model.fault==BU_RX_PAUSE_REFUSED)
                    bu_model_store(BU_TXPAUSE,1,0);
                if(bu_model.fault>=BU_BOARD_OK && bu_model.fault!=BU_BOARD_NO_REPLY)
                    bu_model_store(BU_FEATURE_MAILBOX,1,BU_FEATURE_REPLY);
            }
            bu_model_store(reg,width,value|0x20000000u);
        }
        if(reg==0x1208 && (value>>31)) {
            assert(bu_model.posted==bu_model.ddma+1);
            unsigned current=bu_model.ddma;
            unsigned count=bu_model_block_size(current);
            uint32_t dest=current<3?0x200000+bu_model.written:bu_model.written-11216;
            assert(bu_model_read(0x1200,4)==0x18780030 && bu_model_read(0x1204,4)==dest);
            assert(value==((current!=0 && current!=3?0xa1000000u:0xa0000000u)|count));
            bu_model.ddma++;bu_model.written+=count;
            if(bu_model.fault!=BU_FW_BUSY)bu_model_store(reg,4,(value&0x7fffffffu)|
                (bu_model.fault==BU_FW_CHECKSUM?0x08000000u:0));
        }
    }
    if(reg<=0xff || (reg>=0x1000 && reg<=0x10ff)) {
        bu_model.echo_expected=true;bu_model.echo=d->descriptor_buffer[0];
    }
    if(closing || dhcp_beacon) {
        if(dhcp_beacon)bu_model_station_receive(6,0);
        else bu_model_receive_completion(true);
    }
    /* A timed bulk-IN event can already be queued when the EP0 doorbell
     * arrives. Publish after it, in controller order across the wrap. */
    unsigned index=xhci.event_dequeue;
    bool cycle=xhci.event_cycle;
    for(unsigned i=0;i<XHCI_EVENT_TRB_COUNT;i++) {
        if((xhci.event_ring[index].control&1)!=cycle) {
            uint64_t pointer=strict_control.status;
            xhci.event_ring[index]=(struct xhci_trb){
                .parameter_low=(uint32_t)pointer,.parameter_high=pointer>>32,
                .status=1u<<24,.control=(32u<<10)|(4u<<24)|(1u<<16)|cycle};
            return;
        }
        if(++index==XHCI_EVENT_TRB_COUNT){index=0;cycle=!cycle;}
    }
    assert(!"modeled event ring full");
}

static void bu_model_receive_event(bool closing,unsigned ahead) {
    struct bu_rx *rx=bu_rx_owner;
    unsigned n=(unsigned)((bu_model.rx_cursor-bu_model.rx_ring)/16);
    assert(rx && n<rx->posted && rx->completed<=n && rx->posted-rx->consumed<=4);
    assert((bu_model_read(BU_CR,2)==0x06ff ||
            (!bu_model.rx_samples && bu_model_read(BU_CR,1)==5)) && bu_model_read(BU_TXPAUSE,1)==0xff);
    uint64_t pointer=bu_model.rx_cursor&~1ull;
    const struct xhci_trb *trb=(const void *)(uintptr_t)pointer;
    uint64_t phys=trb->parameter_low|(uint64_t)trb->parameter_high<<32;
    assert(trb->status==32768 && (trb->control&1) && (phys&0xffff)+32768<=0x10000);
    assert(phys==rx->phys+(n%4)*32768);
    uint8_t *data=(void *)(uintptr_t)phys;
    memset(data,0,80);
    data[0]=54;
    data[24]=0x80;
    memcpy(data+60,"\x00\x09" "Demers2.4" "\x03\x01\x0a",14);
    if(!n && !closing)data[1]=0x40;
    unsigned actual=78;
    if(bu_model.fault==BU_RX_WRONG_EVENT || bu_model.fault==BU_RX_EARLY_STALE)pointer+=16;
    else if(ahead && bu_model.fault==BU_RX_DEPTH_DUPLICATE)pointer-=16;
    else {
        bu_model.rx_cursor+=16;
        context_write32(rx->device->output_context,BU_RX_DCI,2,(uint32_t)bu_model.rx_cursor);
        context_write32(rx->device->output_context,BU_RX_DCI,3,bu_model.rx_cursor>>32);
    }
    unsigned index=xhci.event_dequeue+ahead;
    bool cycle=xhci.event_cycle;
    if(index==XHCI_EVENT_TRB_COUNT){index=0;cycle=!cycle;}
    xhci.event_ring[index]=(struct xhci_trb){.parameter_low=(uint32_t)pointer,
        .parameter_high=pointer>>32,.status=(13u<<24)|(BU_RX_BYTES-actual),
        .control=(32u<<10)|(4u<<24)|(BU_RX_DCI<<16)|cycle};
}

static void bu_model_receive_completion(bool closing) {
    bu_model_receive_event(closing,0);
}

static size_t bu_model_air_frame(uint8_t *row,unsigned kind) {
    uint8_t *frame=row+24;
    unsigned length=30;
    memset(row,0,256);
    memcpy(frame+4,hs_spa,6);
    memcpy(frame+10,hs_aa,6);
    memcpy(frame+16,hs_aa,6);
    if(kind==0) {
        frame[0]=0x80;
        memset(frame+4,0xff,6);
        frame[32]=100;
        frame[34]=0x11;
        static const uint8_t tags[]={0,9,'D','e','m','e','r','s','2','.','4',3,1,10,1,1,0x82};
        memcpy(frame+36,tags,sizeof tags);
        memcpy(frame+36+sizeof tags,hs_rsne,sizeof hs_rsne);
        length=36+sizeof tags+sizeof hs_rsne;
    } else if(kind==1) {
        frame[0]=0xb0;
        frame[26]=2;
    } else if(kind==2) {
        frame[0]=0x10;
        frame[24]=0x11;
        frame[28]=1;frame[29]=0xc0;
        frame[30]=1;frame[31]=1;frame[32]=0x82;
        length=33;
    } else {
        static const uint8_t llc[]={0xaa,0xaa,3,0,0,0,0x88,0x8e};
        frame[0]=8;frame[1]=2;
        memcpy(frame+24,llc,sizeof llc);
        const uint8_t *key=kind==3?hs_m1:hs_m3;
        size_t size=kind==3?sizeof hs_m1:sizeof hs_m3;
        memcpy(frame+32,key,size);
        if(kind==4 && bu_model_bad_mic())frame[32+81]^=1;
        length=32+size;
    }
    length+=4;
    row[0]=length;
    return (24+length+7u)&~7u;
}

static size_t bu_model_ccx_record(uint8_t *row,bool extended,unsigned tag,unsigned status,bool short_report) {
    unsigned length=short_report?3u:extended?12u:9u;
    memset(row,0,40);
    row[0]=length;
    row[11]=0x10; /* C2H bit in RX descriptor word 2. */
    row[24]=extended?0xff:0x03;
    if(extended)row[26]=0x0f;
    if(!short_report) {
        row[24+(extended?10:8)]=tag;
        row[24+(extended?11:2)]=status;
    }
    return (24+length+7u)&~7u;
}

static unsigned bu_model_rx_ordinal(void) {
    uint64_t offset=(bu_model.rx_cursor&~1ull)-(bu_model.rx_ring&~1ull);
    return bu_model.rx_links*BU_RX_RING_TDS+(unsigned)(offset/16);
}

static uint64_t bu_model_rx_active_trb(void) {
    uint64_t pointer=bu_model.rx_cursor&~1ull;
    uint64_t base=bu_model.rx_ring&~1ull;
    if(pointer==base+BU_RX_RING_TDS*16) {
        const struct xhci_trb *link=(const void *)(uintptr_t)pointer;
        assert((link->control>>10)==XHCI_TRB_TYPE_LINK && (link->control&2) &&
               (link->control&1)==(bu_model.rx_cursor&1));
        assert((link->parameter_low|((uint64_t)link->parameter_high<<32))==base);
        bu_model.rx_links++;
        bu_model.rx_cursor=base|!(bu_model.rx_cursor&1);
        pointer=base;
    }
    const struct xhci_trb *transfer=(const void *)(uintptr_t)pointer;
    assert((transfer->control&1)==(bu_model.rx_cursor&1));
    return pointer;
}

static void bu_model_station_receive(unsigned kind,unsigned ahead) {
    struct bu_rx *rx=bu_rx_owner;
    unsigned n=bu_model_rx_ordinal();
    uint64_t pointer=bu_model_rx_active_trb();
    assert(n<rx->posted && rx->posted-rx->consumed<=rx->slots &&
           bu_model_read(BU_CR,1)==0xff);
    uint8_t *data=rx->buffer+(n%rx->slots)*BU_RX_BYTES;
    size_t actual;
    if(kind==5) {
        const struct bu_station *sta=rx->station;
        assert(sta->desktop && sta->m4_tx.radio.active);
        unsigned status=0;
#ifdef SRVROS_RTL8188CU_IP_TEST
        if(bu_station_desktop_no_offer)status=0x40;
#endif
        actual=bu_model_ccx_record(data,true,sta->m4_tx.tag,status,false);
    } else if(kind==6) {
        /* A real descriptor and FCS-sized tail, with the target AP's TIM. */
        actual=72;
        memset(data,0,actual);
        data[0]=46;
        uint8_t *beacon=data+24;
        beacon[0]=0x80;
        memset(beacon+4,0xff,6);
        memcpy(beacon+10,hs_aa,6);
        memcpy(beacon+16,hs_aa,6);
        beacon[36]=5;beacon[37]=4;beacon[39]=2;beacon[40]=1;
    } else actual=bu_model_air_frame(data,kind);
    if(kind==1) {
        /* A C2H record must never be treated as the AP's Auth reply. */
        data[11]=0x10;
        data[24+28]=13;
        bool missing=false,acked=true;
#ifdef SRVROS_RTL8188CU_IP_TEST
        missing=bu_station_ip_auth_no_reply;
        acked=!missing || bu_station_ip_auth_ack_no_reply;
#endif
        actual+=bu_model_ccx_record(data+actual,false,8,0,false);
        actual+=bu_model_ccx_record(data+actual,false,4,0,true);
        actual+=bu_model_ccx_record(data+actual,missing,4,acked?0:0x40,false);
        uint8_t *reply=data+actual;
        actual+=bu_model_air_frame(reply,missing && acked?0u:kind);
        if(missing && !acked) {
            reply[1]|=0x40; /* Correct addresses, failed FCS. */
            reply=data+actual;
            actual+=bu_model_air_frame(reply,kind);
            reply[28]^=1; /* Valid envelope for a different station. */
        }
    }
    /* The AP can deliver the association reply and M1 in one USB completion. */
    if(kind==2)actual+=bu_model_air_frame(data+actual,3);
    bu_model.rx_cursor+=16;
    context_write32(rx->device->output_context,BU_RX_DCI,2,(uint32_t)bu_model.rx_cursor);
    unsigned index=xhci.event_dequeue+ahead;
    bool cycle=xhci.event_cycle;
    if(index>=XHCI_EVENT_TRB_COUNT){index-=XHCI_EVENT_TRB_COUNT;cycle=!cycle;}
    xhci.event_ring[index]=(struct xhci_trb){.parameter_low=(uint32_t)pointer,
        .parameter_high=pointer>>32,.status=(13u<<24)|(BU_RX_BYTES-(unsigned)actual),
        .control=(32u<<10)|(4u<<24)|(BU_RX_DCI<<16)|cycle};
}

static void bu_model_station_out(struct xhci_device *d,unsigned dci) {
    unsigned post=bu_model.station_posts++%5;
    uint64_t *cursor=dci==BU_OUT_DCI?&bu_model.cursor:&bu_model.eapol_cursor;
    const struct xhci_trb *trb=(const void *)(uintptr_t)d->bulk_trb;
    uint64_t address=trb->parameter_low|(uint64_t)trb->parameter_high<<32;
    const uint8_t *data=(const void *)(uintptr_t)address;
    const uint8_t *frame=data+48;
    assert(d->bulk_pending && d->bulk_dci==dci && d->bulk_trb==(*cursor&~1ull));
    assert(bu_model.rf_grant==0x7703 && bu_model_read(BU_CR,1)==0xff &&
           !bu_model_read(BU_TXPAUSE,1) && bu_rx_owner);
    if(bu_model_preserved_station()) {
        assert(bu_rx_owner->slots==8 && bu_rx_owner->posted-bu_rx_owner->completed==4);
        if(post==2)assert(bu_rx_owner->completed>bu_rx_owner->consumed);
    }
    assert(data[2]==48 && trb->status==(unsigned)(48+data[0]+(data[1]<<8)));
    assert(!memcmp(frame+4,hs_aa,6) && !memcmp(frame+10,hs_spa,6) && !memcmp(frame+16,hs_aa,6));
    uint16_t checksum=0;
    for(unsigned i=0;i<32;i+=2)checksum^=data[i]|(uint16_t)data[i+1]<<8;
    assert(!checksum);
    if(dci==BU_OUT_DCI) {
        assert(context_read32(d->output_context,dci,4)==0);
        if(post==0) {
            static const uint8_t auth[48]={[0]=0x1e,[2]=0x30,[3]=0x84,[5]=0x12,[6]=8,[13]=5,
                [10]=0x08,[24]=0x04,[28]=0x2a,[29]=0x93,[33]=0x80};
            assert(!memcmp(data,auth,sizeof auth));
            assert(bu_model.h2c_posts==3 && bu_rx_owner->posted-bu_rx_owner->completed==4);
            uint32_t drained=BU_H2C_START+(bu_model.fault==BU_STA_QUEUE_REBASED?0u:96u);
            assert(bu_model_read(BU_H2C_WP,4)==drained && bu_model_read(BU_H2C_RP,4)==drained);
        }
        assert(data[3]==0x84 && data[5]==0x12 && data[6]==8 && data[13]==5 && data[33]==0x80);
        assert(frame[0]==(post==0?0xb0:post==1?0:0xc0));
    } else {
        assert((post==2 || post==3) && data[3]==4 && data[5]==7 && frame[0]==8 && frame[1]==1);
        assert(frame[30]==0x88 && frame[31]==0x8e);
        assert(!memcmp(frame+32,post==2?hs_m2:hs_m4,post==2?sizeof hs_m2:sizeof hs_m4));
        bool report=bu_rx_owner->station->desktop && post==3;
        assert(data[10]==(report?8:0) && data[24]==
            (report?bu_station_data_tag(bu_rx_owner->station):0));
    }
    uint64_t pointer=d->bulk_trb;
    if(bu_model_auth_pending()) {
        assert(post==0 && dci==BU_OUT_DCI);
        test_time_step=10000;
        return;
    }
    bool wrong=post==2 && bu_model.fault==BU_STA_WRONG_OUT;
    if(wrong) {
        pointer+=16;
        test_time_step=10000;
    } else *cursor+=16;
    xhci.event_ring[xhci.event_dequeue]=(struct xhci_trb){.parameter_low=(uint32_t)pointer,
        .parameter_high=pointer>>32,.status=1u<<24,.control=(32u<<10)|(4u<<24)|(dci<<16)|xhci.event_cycle};
    if(!wrong && post<=2)bu_model_station_receive(post==2?4:post+1,1);
    if(!wrong && post==3 && bu_rx_owner->station->desktop) {
        /* The AP can acknowledge M4 on the radio before opening its port. */
        bu_model.station_authorized_at=test_time+80000u;
        bu_model_station_receive(5,1);
        bu_model_station_receive(4,2);
    }
}

static void bu_model_receive(void) {
    struct bu_rx *rx=bu_rx_owner;
    unsigned n=bu_model.rx_posts++;
    assert(rx && rx->posted==n+1 && rx->posted-rx->consumed<=rx->slots &&
           rx->posted-rx->completed<=4);
    assert(bu_model_read(BU_TXPAUSE,1)==
        (bu_model.rf_grant==0x7703 && bu_model.cut!=BU_CUT_GRANT?0:0xff));
    if(n<4) {
        assert(!bu_model.rx_samples && !bu_model.ddma && !bu_model.posted && !bu_model_read(BU_CR,1));
    } else {
        assert((bu_model.rx_samples==10 || (bu_model.fault>=BU_STA_OK && bu_model.rx_samples==20)) &&
               bu_model.rx_filters_written &&
               bu_model_read(BU_CR,2)==0x06ff && bu_model_read(0x608,4)==0xf410400e);
        uint32_t drained=BU_H2C_START+32*bu_model.h2c_posts;
        if(bu_model.fault==BU_STA_QUEUE_REBASED && !bu_model_read(BU_TXPAUSE,1))drained=BU_H2C_START;
        assert(bu_model.h2c_posts>=2 && bu_model_read(BU_H2C_WP,4)==drained && bu_model_read(BU_H2C_RP,4)==drained);
    }
    const struct xhci_trb *td=(const void *)(uintptr_t)(bu_model.rx_ring-1+(n%BU_RX_RING_TDS)*16);
    uint64_t phys=td->parameter_low|(uint64_t)td->parameter_high<<32;
    assert((td->control&1)==!(n/BU_RX_RING_TDS&1u));
    assert(td->status==32768 && phys==rx->phys+(n%rx->slots)*32768 && !(phys&32767));
}

static void bu_model_depth_tick(void) {
#ifdef SRVROS_RTL8188CU_IP_TEST
    if(bu_station_ip_fixture && bu_ip.live && !strict_control.device)bu_test_ip_rx();
#endif
    if(bu_model.fault>=BU_STA_OK && bu_model.rx_samples==10 && !strict_control.device &&
       bu_rx_owner && !bu_model.rx_depth_event) {
        bu_model.rx_depth_event=true;
        if(bu_model.fault!=BU_STA_CUT_NO_BEACON)bu_model_station_receive(0,0);
    }
    if(bu_model.fault!=BU_RX_OK && bu_model.fault!=BU_RX_DEPTH_OK && bu_model.fault!=BU_RX_DEPTH_DUPLICATE &&
       bu_model.fault!=BU_RX_WRONG_EVENT && bu_model.fault!=BU_RX_PAUSE_RESET)return;
    if(bu_model.rx_samples==10 && !strict_control.device && bu_rx_owner &&
       bu_rx_owner->posted==4 && !bu_model.rx_depth_event) {
        bu_model.rx_depth_event=true;
        bu_model_receive_event(false,0);
        if(bu_model.fault!=BU_RX_WRONG_EVENT)bu_model_receive_event(false,1);
    }
}

static void bu_model_mmio(uint64_t offset,uint32_t value) {
    struct xhci_device *d=device_by_slot(4);
    if(offset==xhci.db_base && !value)bu_model_command(d);
    else if(offset==xhci.db_base+16 && value==10) {
        if(bu_model.fault>=BU_STA_OK && bu_model.h2c_posts==3)bu_model_station_out(d,value);
        else if(bu_model.ddma==40)bu_model_h2c(d);
        else bu_model_bulk(d);
    }
    else if(offset==xhci.db_base+16 && value==BU_EAPOL_DCI) {
#ifdef SRVROS_RTL8188CU_IP_TEST
        if(bu_station_ip_fixture && bu_ip.live) {
            assert(bu_rx_owner->posted-bu_rx_owner->completed==4 && d->bulk_pending &&
                   d->bulk_trb==(bu_model.eapol_cursor&~1ull));
            const struct xhci_trb *trb=(const void *)(uintptr_t)d->bulk_trb;
            uint64_t address=trb->parameter_low|(uint64_t)trb->parameter_high<<32;
            if(bu_station_ip_stall){test_time_step=10000;return;}
            bu_test_ip_tx((const void *)(uintptr_t)address,trb->status);
            uint64_t pointer=d->bulk_trb;
            const struct xhci_bulk_endpoint *ep=&bu_ip.up->eapol;
            assert((trb->control&1)==(bu_model.eapol_cursor&1));
            bu_model.eapol_cursor=(ep->ring_phys+ep->enqueue*sizeof *trb)|ep->cycle;
            bu_test_ip_out_event(pointer);
        } else
#endif
        bu_model_station_out(d,value);
    }
    else if(offset==xhci.db_base+16 && value==BU_RX_DCI)bu_model_receive();
    else if(offset==xhci.db_base+16 && value==1)bu_model_control();
    else {
        rtl8822bu_probe_model(offset,value);
#ifdef SRVROS_RTL8188CU_IP_TEST
        if(bu_station_ip_backlog && offset==xhci.db_base+4 && value==1 &&
           bu_model.station_posts==1 && !bu_model.backlog_injected) {
            struct bu_rx *rx=bu_rx_owner;
            assert(rx->posted-rx->completed==4 && rx->completed-rx->consumed==1);
            struct xhci_trb hub=xhci.event_ring[xhci.event_dequeue];
            unsigned index=xhci.event_dequeue+4;
            if(index>=XHCI_EVENT_TRB_COUNT){index-=XHCI_EVENT_TRB_COUNT;hub.control^=1;}
            xhci.event_ring[index]=hub;
            for(unsigned i=0;i<4;i++)bu_model_station_receive(0,i);
            bu_model.backlog_injected=true;
        }
        if(bu_station_ip_rx_noise==BU_TEST_RX_LIMIT_NOISE && offset==xhci.db_base+4 && value==1 &&
           bu_model.station_posts==4 && bu_ip.retired && !bu_model.leave_rx_injected) {
            struct bu_rx *rx=bu_rx_owner;
            assert(rx->posted==60 && rx->posted-rx->completed==4);
            struct xhci_trb hub=xhci.event_ring[xhci.event_dequeue];
            unsigned index=xhci.event_dequeue+1;
            if(index==XHCI_EVENT_TRB_COUNT){index=0;hub.control^=1;}
            xhci.event_ring[index]=hub;
            bu_model_station_receive(0,0);
            bu_model.leave_rx_injected=true;
        }
#endif
    }
}

static bool bu_model_delay(uint64_t us) {
    assert(us==1000 || us==50 || us==200000 || (us==13 && bu_model.fault>=BU_RX_OK) ||
        (us==25000 && bu_model.fault>=BU_STA_OK));
    if(us==200000) {
        assert(bu_model.phy_started && (bu_model.phy_writes==2333 || bu_model.phy_writes==2696));
        bu_model.phy_delays++;
    }
    test_time+=us;
    return true;
}

static void bu_model_reset(const uint8_t *image,const uint8_t *phy,enum bu_firmware_fault fault) {
    memset(&bu_model,0,sizeof bu_model);bu_model.image=image;bu_model.phy=phy;bu_model.fault=fault;
    bu_model_store(0x100,1,fault==BU_FW_WARM?0:0xea);
    bu_model_store(0x6,1,3);bu_model_store(0x80,2,0x78);
    bu_model_store(0xec,4,0x1f000004);
    if((fault>=BU_FW_COLD_LATCH && fault<=BU_FW_OTHER_STATUS) || bu_model_cold_board()) {
        bu_model_store(0xf5,1,fault==BU_FW_OTHER_STATUS?0x11:0x10);
        bu_model_store(0x80,4,fault==BU_FW_OTHER_LATCH?0x00600003:0x00600001);
        bu_model_store(0x1d,1,1);
    }
    if(fault==BU_FW_COLD_DMA_BUSY)bu_model_store(0x1208,4,0x80000000);
    if(fault==BU_FW_FLASH) {
        bu_model_store(0x80,4,0x00100078);
        bu_model_store(0x40,4,0x00080200);
    }
    if(fault==BU_FW_ENTRY_MCU)bu_model_store(0x80,2,0xc078);
    bu_model_store(0x3,1,0xd8);bu_model_store(0x550,1,0x14);
    bu_model_store(0x254,1,8);
    bu_model_store(BU_RX_SECCFG,2,0x3100);
    bu_model_store(BU_RX_MAC_REPORT+3,1,fault==BU_RX_MAC_RESET_BUSY?0x5e:0x56);
    bu_model_store(0x280,4,0x80001234u);
    bu_model_store(0x1700,4,0x20000000);
    bu_model.rf_grant=0xdf03;
    bool board=fault>=BU_BOARD_OK;
    if(board) {
        bu_model_store(BU_EFUSE_CTRL,4,fault==BU_BOARD_BAD_MODE?0x906000ff:0xb163f0ff);
        bu_model_store(BU_EFUSE_LDO,4,fault==BU_BOARD_BAD_BANK?0x98000100:0x18000000);
        bu_model_store(BU_FEATURE_MAILBOX+6,4,fault==BU_BOARD_WRONG_FEATURE?0xff37ff72:0xff57ff72);
    }
}

static void test_rtl8822bu_firmware(const char *path,const char *phy_path,bool passive) {
    static uint8_t image[BU_FW_BYTES];
    static uint8_t phy[BU_PHY_BYTES];
    FILE *file=fopen(path,"rb");
    assert(file && fread(image,1,sizeof image,file)==sizeof image && fgetc(file)==EOF && !fclose(file));
    assert(bu_image_valid(image,sizeof image));
    if(phy_path) {
        file=fopen(phy_path,"rb");
        assert(file && fread(phy,1,sizeof phy,file)==sizeof phy && fgetc(file)==EOF && !fclose(file));
        assert(bu_phy_profile_valid(phy,sizeof phy));
    }
    enum bu_firmware_fault first=BU_FW_OK;
    enum bu_firmware_fault last=passive?BU_STA_ASSOC_PRESERVE_CONTROL_PENDING:phy_path?BU_PHY_STUCK_RF:BU_BOARD_BAD_STOP;
#ifdef SRVROS_RTL8188CU_IP_TEST
    if(bu_station_ip_fixture)first=last=BU_STA_IP;
#endif
    for(enum bu_firmware_fault fault=first;fault<=last;fault++) {
        struct xhci_device *rtl=rtl_hub_fixture(),*d=&xhci.devices[3];
        d->device_bcd=0x0210;d->configuration_count=1;d->ep0_max_packet=64;
        uint8_t *command_memory;
        assert(allocate_device_runtime(d) && alloc_frame_zero(&xhci.command_ring_phys,(void **)&command_memory));
        xhci.command_ring=(void *)command_memory;xhci.command_cycle=true;
        test_time_step=1;bu_probe_case=BU_OK;bu_leaf_requests=bu_hub_reads=0;
        native_boundary_mmio_hook=rtl8822bu_probe_model;
        assert(xhci_rtl8822bu_capture_identity());
        bu_model_reset(image,phy,fault);
        bool board=fault>=BU_BOARD_OK;
        rtl_test_clock=true;rtl_test_delay=bu_model_delay;
        if(fault==BU_FW_MISSING)test_time_step=10000;
        native_boundary_mmio_hook=bu_model_mmio;
        native_boundary_clock_hook=bu_model_depth_tick;
        if(fault==BU_FW_IMAGE)image[0]^=1;
        bool safe=false;
        if(fault>=BU_STA_OK) {
            bool station_ok=fault==BU_STA_OK || fault==BU_STA_QUEUE_REBASED || fault==BU_STA_ASSOC_PRESERVE_OK;
            bool control_refused=fault==BU_STA_QUEUE_BUSY || fault==BU_STA_QUEUE_INVALID;
            bool control_failed=control_refused || fault==BU_STA_CONTROL_PENDING ||
                fault==BU_STA_CONTROL_UNDRAINED || fault==BU_STA_ASSOC_PRESERVE_CONTROL_PENDING;
            test_console_printf_hook=bu_model_out_log;
            uint8_t credential[53]={'S','R','B','U','W','P','A',1};
            memcpy(credential+8,hs_spa,6);
            memcpy(credential+14,hs_aa,6);
            memcpy(credential+20,hs_pmk,32);
            if(fault>=BU_STA_CUT_RX_ONLY)
                bu_model.cut=fault<=BU_STA_CUT_UNPAUSE?BU_CUT_RX_ONLY+fault-BU_STA_CUT_RX_ONLY:BU_CUT_BEACON;
            if(fault>=BU_STA_TRACE_RESTORE)bu_model.cut=BU_CUT_DMA;
            if(fault>=BU_STA_BITS_OK)bu_model.cut=BU_CUT_DMA_BITS;
            if(fault>=BU_STA_PRESERVE_OK)bu_model.cut=BU_CUT_DMA_PRESERVE;
            if(fault>=BU_STA_ASSOC_PRESERVE_OK)bu_model.cut=BU_STATION_PRESERVE;
#ifdef SRVROS_RTL8188CU_IP_TEST
            if(fault==BU_STA_IP) {
                bu_model.cut=BU_STATION_IP;
                station_ok=!bu_station_ip_no_offer && !bu_station_ip_stall && !bu_station_ip_no_arp &&
                    !bu_station_ip_auth_no_reply && !bu_station_ip_syn_noack;
            }
#endif
            credential[52]=bu_model.cut;
#ifdef SRVROS_RTL8188CU_IP_TEST
            if(bu_station_desktop_fixture) {
                unsigned station_posts=10;
                if(bu_station_desktop_retry_blocked)station_posts=4;
                if(bu_station_desktop_no_offer || bu_station_desktop_late_ack ||
                   bu_test_dhcp_delivery==BU_TEST_DHCP_NAK)station_posts=5;
                if(bu_test_dhcp_delivery==BU_TEST_DHCP_REQUEST_DROPPED ||
                   bu_test_dhcp_delivery==BU_TEST_DHCP_ACK_MISSING)station_posts=20;
                assert(xhci_rtl8822bu_run_desktop(image,sizeof image,phy,sizeof phy,
                    credential,sizeof credential,NULL,bu_test_desktop_begin,bu_test_desktop_running,
                    bu_test_replug_case!=0,bu_test_replug_check,&safe)
                    ==((!bu_test_replug_case || bu_test_replug_case==1) && !bu_test_replug_checks_fail &&
                       !bu_station_desktop_no_offer && !bu_station_desktop_late_ack && !bu_station_desktop_retry_blocked &&
                       bu_test_dhcp_delivery!=BU_TEST_DHCP_NAK));
                if(bu_test_replug_case) {
                    bu_test_replug_assert(safe);
                    test_console_printf_hook=NULL;
                    return;
                }
                assert(safe && !bu_rx_owner && !d->bulk_pending && bu_model.configure==3 &&
                    bu_model.rx_stops==1 && bu_model.eapol_stop==1 && bu_model.stop==1 &&
                    bu_model.station_posts==station_posts &&
                    bu_model.rf_grant==0xdf03 &&
                    !bu_model_read(BU_CR,1));
                test_console_printf_hook=NULL;
                return;
            }
#endif
            assert(xhci_rtl8822bu_capture_wpa2(image,sizeof image,phy,sizeof phy,credential,52+!!bu_model.cut,&safe)==
                station_ok);
            assert(safe && !bu_rx_owner && !d->bulk_pending && bu_model.configure==3);
#ifdef SRVROS_RTL8188CU_IP_TEST
            if(fault==BU_STA_IP) {
                assert(bu_model.rx_stops==1 && bu_model.eapol_stop==1 && bu_model.stop==1 &&
                    bu_model.rf_grant==0xdf03 && !bu_model_read(BU_CR,1));
                assert(bu_model.station_posts==(bu_station_ip_auth_no_reply?1u:bu_station_ip_stall?4u:5u));
                test_console_printf_hook=NULL;
                return;
            }
#endif
            if(bu_model.cut && !bu_model_preserved_station()) {
                bool attempted=fault!=BU_STA_CUT_NO_BEACON && fault!=BU_STA_TRACE_INVALID;
                unsigned grant_writes=bu_model_trace_count()?0:
                    bu_model.cut>=BU_CUT_GRANT?3:bu_model.cut>=BU_CUT_SCAN_ENABLE?2:0;
                assert(bu_model.cut_logs==(fault!=BU_STA_CUT_NO_BEACON) && bu_model.h2c_posts==2u+attempted);
                assert(bu_model.trace_logs==bu_model_trace_count());
                assert(!bu_model.station_posts && bu_model.eapol_stop && bu_model.stop && bu_model.rx_stops);
                assert(bu_model.rf_grant_writes==grant_writes && bu_model.rf_grant==0xdf03);
                assert(!bu_model_read(BU_CR,1) && bu_model_read(BU_TXPAUSE,1)==0xff);
                assert(bu_model.cursor==bu_model.ring+16*(attempted && !bu_model_cut_pending()?43:42));
                if(bu_model_cut_pending())
                    assert(d->bulk_done && d->bulk_completion==26 && d->bulk_remaining==80);
                if(attempted && !bu_model_cut_pending()) {
                    unsigned advance=bu_model_trace_rebased(6)?32:96;
                    assert(bu_model_read(BU_H2C_WP,4)==BU_H2C_START+advance);
                    assert(bu_model_read(BU_H2C_RP,4)==BU_H2C_START+(fault==BU_STA_CUT_UNDRAINED?64:advance));
                }
                test_console_printf_hook=NULL;
                continue;
            }
            assert(bu_model.eapol_stop==1 && bu_model.stop==1 && bu_model.rx_stops==1 &&
                bu_model.rf_grant_writes==(control_failed?0u:fault==BU_STA_OUT_AVG_DRIFT?2u:3u) &&
                bu_model.rf_grant==0xdf03 && !bu_model_read(BU_CR,1));
            if(bu_model.cut==BU_STATION_PRESERVE)assert(bu_model.trace_logs==4 && bu_model.cut_logs==1);
            test_console_printf_hook=NULL;
            if(bu_model_auth_pending()) {
                assert(bu_model.station_posts==1 && bu_model.cursor==(d->bulk_trb|1));
            } else if(control_failed || fault==BU_STA_OUT_AVG_DRIFT) {
                assert(!bu_model.station_posts);
            } else {
                assert(bu_model.station_posts==(station_ok?5u:bu_model_bad_mic()?4u:3u));
            }
            assert(bu_model.auth_device_logs==bu_model_auth_pending());
            assert(bu_model.auth_stop_logs==bu_model_auth_pending());
            assert(bu_model.h2c_posts==(control_refused?2u:3u));
            continue;
        }
        bool success=fault==BU_FW_OK || fault==BU_FW_FLASH || fault==BU_FW_COLD_LATCH ||
            fault==BU_BOARD_OK || fault==BU_PHY_OK || fault==BU_RX_OK || fault==BU_RX_DEPTH_OK ||
            fault==BU_RX_PAUSE_RESET;
        if(fault>=BU_RX_OK) {
            test_console_printf_hook=bu_model_out_log;
            assert(xhci_rtl8822bu_capture_passive(image,sizeof image,phy,sizeof phy,&safe)==success);
            test_console_printf_hook=NULL;
            assert(!bu_rx_owner && !bu_model_read(BU_CR,1) && (bu_model_read(0x1f,1)&7)==0);
            assert(bu_model.channel_writes==(fault==BU_RX_EP_AVG_DRIFT || fault==BU_RX_EARLY_STALE ||
                fault==BU_RX_EARLY_FW_SHORT || fault==BU_RX_PAUSE_REFUSED?0:fault==BU_RX_TUNE_FAIL?2:4));
            bool armed=fault!=BU_RX_EP_AVG_DRIFT;
            bool uploaded=armed && fault!=BU_RX_EARLY_FW_SHORT;
            bool board_ready=uploaded && fault!=BU_RX_EARLY_STALE;
            bool firmware_ready=board_ready && fault!=BU_RX_TUNE_FAIL && fault!=BU_RX_LLT_STUCK &&
                fault!=BU_RX_FILTER_DRIFT && fault!=BU_RX_PAUSE_REFUSED && fault<BU_H2C_BAD_LIMIT;
            bool dma_ready=firmware_ready && fault!=BU_RX_SEC_SETUP_DRIFT;
            bool admitted=dma_ready && fault!=BU_RX_FIFO_BOUNDARY_DRIFT;
            unsigned extra=(fault==BU_RX_OK || fault==BU_RX_DEPTH_OK || fault==BU_RX_DEPTH_DUPLICATE ||
                            fault==BU_RX_DEPTH_TRANSITION || fault==BU_RX_EARLY_VALID || fault==BU_RX_PAUSE_RESET);
            assert(bu_model.rx_posts==(armed?4u+extra:0u));
            assert(bu_model.pause_writes==(fault==BU_RX_PAUSE_REFUSED?3u:fault==BU_RX_PAUSE_RESET?2u:1u));
            unsigned commands=firmware_ready || fault>=BU_H2C_UNDRAINED?2:
                fault>=BU_H2C_OUT_SHORT && fault<=BU_H2C_OUT_WRONG_TRB?1:0;
            assert(bu_model.h2c_posts==commands && !d->bulk_pending);
            assert(bu_model.out_event_logs==(unsigned)uploaded+commands);
            assert(bu_model.out_state_logs==3u+uploaded+2*commands);
            assert(bu_model.out_device_logs==(fault>=BU_H2C_OUT_SHORT && fault<=BU_H2C_OUT_WRONG_TRB));
            bool queue_setup=board_ready && fault!=BU_RX_TUNE_FAIL && fault!=BU_RX_PAUSE_REFUSED;
            assert(bu_model.h2c_status_writes==queue_setup);
            assert(bu_model.h2c_status_reads==2*bu_model.h2c_status_writes+bu_model.out_device_logs);
            assert(bu_model.rx_filters_written==(queue_setup && fault!=BU_RX_LLT_STUCK &&
                fault!=BU_H2C_BAD_LIMIT && fault!=BU_H2C_INIT_STUCK));
            assert(bu_model.rx_stops==1);
            bool scan_enabled=admitted && fault!=BU_RX_GRANT_ADMIT_DRIFT;
            assert(bu_model.rf_scan_enables==scan_enabled);
            assert(bu_model.rf_grant_writes==(admitted?(fault==BU_RX_BAD_STOP?1u:2u):0u));
            assert(bu_model.rf_grant==(fault==BU_RX_BAD_STOP || fault==BU_RX_GRANT_RESTORE_DRIFT?0xdd03u:0xdf03u));
            assert(bu_model.rx_samples==(scan_enabled && fault!=BU_RX_MAC_RESTORE_DRIFT?
                (fault==BU_RX_GRANT_LOST?10u:20u):0u));
            unsigned mac_writes=admitted?10u:0u,mac_reads=admitted?8u:0u;
            if(fault==BU_RX_MAC_SELECTOR_DRIFT){mac_writes=4;mac_reads=2;}
            if(fault==BU_RX_MAC_RESET_BUSY){mac_writes=0;mac_reads=0;}
            if(fault==BU_RX_MAC_RESTORE_DRIFT){mac_writes=5;mac_reads=4;}
            if(fault==BU_RX_GRANT_ADMIT_DRIFT){mac_writes=0;mac_reads=0;}
            if(fault==BU_RX_GRANT_LOST){mac_writes=5;mac_reads=4;}
            assert(bu_model.rx_mac_writes==mac_writes && bu_model.rx_mac_reads==mac_reads);
            unsigned mac_selector=fault==BU_RX_MAC_RESET_BUSY?0x5e:fault==BU_RX_MAC_RESTORE_DRIFT?0x46:0x56;
            assert(bu_model_read(BU_RX_MAC_REPORT+3,1)==mac_selector);
            assert(bu_model.rx_security_written==firmware_ready);
            assert(bu_model.rx_dma_written==dma_ready);
            unsigned fifo_writes=admitted?6u:0u;
            if(fault==BU_RX_BAD_STOP)fifo_writes-=3;
            assert(bu_model.rx_fifo_writes==fifo_writes);
            assert(bu_model_read(0x280,4)==(fault==BU_RX_BAD_STOP?0x2003u:
                fault==BU_RX_FIFO_RESTORE_DRIFT?0x80001235u:0x80001234u));
            assert(bu_model.rx_security_policy_writes==2u*bu_model.rx_security_written &&
                   bu_model.rx_security_rcr_reloaded==bu_model.rx_security_written &&
                   bu_model.rx_security_cr_restored==bu_model.rx_security_written);
            assert(bu_model_read(BU_RX_SECCFG,2)==(fault==BU_RX_SEC_RESTORE_DRIFT?0x31cfu:0x3100u));
            assert(bu_model.rx_depth_event==(fault==BU_RX_OK || fault==BU_RX_DEPTH_OK ||
                fault==BU_RX_DEPTH_DUPLICATE || fault==BU_RX_WRONG_EVENT || fault==BU_RX_PAUSE_RESET));
            assert(bu_model.rx_llt_polls==(!queue_setup?0:fault==BU_RX_LLT_STUCK?100:1));
            if(fault==BU_RX_CLOSING)assert(bu_model.rx_cursor==bu_model.rx_ring+16);
        } else if(fault>=BU_PHY_OK) {
            if(fault==BU_PHY_BAD_PROFILE)phy[2]^=1;
            assert(xhci_rtl8822bu_capture_phy(image,sizeof image,phy,sizeof phy,&safe)==success);
            if(fault==BU_PHY_BAD_PROFILE)phy[2]^=1;
            assert(bu_model.phy_started==(fault!=BU_PHY_BAD_PROFILE));
            assert(bu_model.phy_writes==(bu_model.phy_started?BU_PHY_ROWS:0));
            assert(bu_model.phy_delays==(bu_model.phy_started?2:0));
            assert((bu_model_read(0x1f,1)&7)==(fault==BU_PHY_STUCK_RF?7:0));
        } else {
            assert((board?xhci_rtl8822bu_capture_board:xhci_rtl8822bu_capture_firmware)
                (image,sizeof image,&safe)==success);
        }
        if(fault==BU_FW_IMAGE)image[0]^=1;
        assert(safe==(fault!=BU_FW_BAD_STOP && fault!=BU_BOARD_BAD_STOP && fault!=BU_FW_BUSY && fault!=BU_PHY_STUCK_RF &&
            fault!=BU_FW_PLATFORM_MCU && fault!=BU_FW_COLD_DMA_BUSY && fault!=BU_RX_BAD_STOP &&
            fault!=BU_RX_SEC_RESTORE_DRIFT && fault!=BU_RX_FIFO_RESTORE_DRIFT &&
            fault!=BU_RX_PAUSE_REFUSED && fault!=BU_RX_GRANT_RESTORE_DRIFT));
        assert(!bu_model.echo_expected && !rtl->control_success && !xhci.devices[2].control_success && !network_count);
        if(success)assert(bu_model.posted==40 && bu_model.ddma==40 && !d->bulk_pending && bu_model.stop);
        if(fault==BU_FW_IMAGE)assert(!bu_model.posted && !bu_model.configure && !bu_model.echoes);
        if(fault==BU_FW_WARM || fault==BU_FW_ENTRY_MCU)assert(!bu_model.posted && !bu_model.register_writes);
        if(fault==BU_FW_OTHER_LATCH || fault==BU_FW_OTHER_STATUS)assert(!bu_model.posted && !bu_model.register_writes);
        if(fault==BU_FW_COLD_DMA_BUSY)assert(!bu_model.posted && bu_model_read(0x80,4)==0x80600001);
        assert(bu_model.latch_clears==bu_model_cold_board());
        if(fault==BU_FW_PLATFORM_MCU)assert(!bu_model.posted && bu_model_read(0x80,2)==0xc078);
        if(fault==BU_FW_SHORT || fault==BU_FW_MISSING)assert(bu_model.posted==1 && !bu_model.ddma && !d->bulk_pending);
        if(fault==BU_RX_EP_AVG_DRIFT || fault==BU_RX_EARLY_FW_SHORT || fault==BU_RX_EARLY_STALE) {
            assert(!bu_model.feature_acks && !bu_model.efuse_reads && bu_model.stop==1);
            assert(bu_model.posted==(fault==BU_RX_EARLY_STALE?40u:fault==BU_RX_EARLY_FW_SHORT?1u:0u));
        } else if(board) {
            unsigned reads=BU_EFUSE_BYTES;
            if(fault==BU_BOARD_BAD_BANK || fault==BU_BOARD_BAD_MODE)reads=0;
            if(fault==BU_BOARD_WRONG_ADDR)reads=1;
            bool ack=fault==BU_BOARD_OK || fault==BU_BOARD_WRONG_FEATURE ||
                fault==BU_BOARD_NO_ACK || fault==BU_BOARD_BAD_STOP || fault>=BU_PHY_OK;
            assert(bu_model.posted==40 && bu_model.stop==1 && bu_model.efuse_reads==reads && bu_model.feature_acks==ack);
        }
    }
    uint8_t logical[BU_EFUSE_LOGICAL_BYTES];
    assert(!bu_decode_efuse((uint8_t[]){0xef},1,logical));
    assert(!bu_decode_efuse((uint8_t[]){0x0e,0x29},2,logical));
    assert(!bu_decode_efuse((uint8_t[]){0x0f,0xce,0,0,0xff},5,logical));
    assert(bu_decode_efuse((uint8_t[]){0x0e,0x29,0x81,0x0e,0x01,0x02,0xff},7,logical));
    assert(logical[0]==1 && logical[1]==2 && logical[2]==0xff);
    native_boundary_mmio_hook=NULL;native_boundary_clock_hook=NULL;rtl_test_delay=NULL;rtl_test_clock=false;
    puts("rtl8822bu: PASS native firmware upload, forty USB packets, both DDMA sections, MCU ready and endpoint retirement");
    puts("rtl8822bu: PASS cold flash selection, exact WLRF1 bit isolation and active MCU refusal");
    puts("rtl8822bu: PASS captured cold latch, CPU and DDMA ownership checks, and mismatched signature refusals");
    puts("rtl8822bu: PASS image and warm refusal, short/missing OUT, checksum, missing ready, wrong stop and busy DDMA");
    puts("rtl8822bu: PASS native board eFuse and firmware reply, no RF/program power, stale address and bad board/mailbox refusals");
    if(phy_path)puts("rtl8822bu: PASS native RFE3 tables, two RF delays, TX inhibited, profile and crystal refusal, and RF retirement");
    if(passive)puts("rtl8822bu: PASS native tuning, 32 KiB bulk IN, beacon parsing, stale/timeout and retirement refusal");
    if(passive)puts("rtl8822bu: PASS read-only pre/post PHY and DMA counters and closing completion excluded from discovery");
    if(passive)puts("rtl8822bu: PASS restoring TX pause after MCU startup and refusing unverified pause");
    if(passive)puts("rtl8822bu: PASS MAC counters, unavailable and mismatched samples, selector restoration and restore refusal");
    if(passive)puts("rtl8822bu: PASS verified RF grant before scan, admission drift, loss of inhibit and guarded restoration");
    if(passive)puts("rtl8822bu: PASS Linux RX admission order, MAC TX disabled, LLT completion, and filter readback refusal");
    if(passive)puts("rtl8822bu: PASS Netgear four bulk-IN owners before firmware, startup discard, stale event refusal, and early cleanup");
    if(passive)puts("rtl8822bu: PASS native firmware commands, Linux USB bytes, queue entry/drain, short/missing OUT and RX-only restoration");
    if(passive)puts("rtl8822bu: PASS Netgear OUT ring and completion tracing, stale running context, and wrong-TRB refusal");
    if(passive)puts("rtl8822bu: PASS Netgear queue setup order, unavailable status, boundary drift and stuck initialization");
    if(passive)puts("rtl8822bu: PASS native association and WPA2, shared RX completion, bad MIC, stale EAPOL OUT and endpoint retirement");
    if(passive)puts("rtl8822bu: PASS Linux DCI 10 Average TRB Length, exact Auth descriptor, and context drift refusal");
    if(passive)puts("rtl8822bu: PASS captured Linux Auth report fields and checksum, C2H filtering before Auth reply");
    if(passive)puts("rtl8822bu: PASS identical endpoint 5 control at ring index 42 before station setup, four 32 KiB RX owners");
    if(passive)puts("rtl8822bu: PASS control USB timeout, undrained command, invalid and busy cursors, and endpoint retirement");
    if(passive)puts("rtl8822bu: PASS ten native station cutoffs, fixed control TRB, four 32 KiB RX, timeout stop, no beacon and drain failure");
    if(passive)puts("rtl8822bu: PASS read-only H2C pointer trace brackets restore, security and DMA re-enable, with invalid cursor refusal");
    if(passive)puts("rtl8822bu: PASS isolated CR bit transitions and pre-armed DMA queue preservation, with control completion and timeout");
    if(passive)puts("rtl8822bu: PASS queue-preserving association and WPA2 with four live receives, combined association/M1, control and Auth timeout, and bad MIC");
}
