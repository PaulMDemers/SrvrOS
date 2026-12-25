#include "controller_dma.h"
/* Receive-only validation for the measured A6150. The trial tunes both
 * synthesizers on 161 and 10, then samples channel 10 through bulk IN. */
enum {
    BU_RX_DCI=9, BU_RX_BYTES=32768, BU_RX_TDS=32, BU_STA_PROBE_TDS=60, BU_RX_DEPTH=4,
    BU_RX_RING_TDS=XHCI_TRB_COUNT-1,
    BU_STA_RX_BUFFERS=2*BU_RX_DEPTH,
    BU_RX_CR=0x9a,
    BU_RX_SCHEDULE=1u<<5, BU_RX_HOST_TXDMA=1u, BU_RX_TXDMA=1u<<2,
    BU_RX_SEC_ENABLE=1u<<9, BU_RX_SECCFG=0x680, BU_RX_SEC_POLICY=0xcf,
    BU_RX_DMA_MAP=0xf5a0, BU_RX_ARB=1, BU_RX_LLT=0x0208,
    BU_RX_FIFO_END=0x5eff, BU_RX_USB_MODE=0x1e, BU_RX_AGG_ENABLE=1u<<2,
    BU_RX_AGG_TH=0x280, BU_RX_AGG_SCAN=0x2003,
    BU_RX_FILTER0=0xffffffffu, BU_RX_FILTER2=0xffff, BU_RX_RCR=0xf410400e,
    BU_RX_MAC_REPORT=0x664, BU_RX_MAC_SELECTOR=0xf4, BU_RX_MAC_RESET=1u<<3,
    BU_H2C_CR=BU_RX_CR|BU_RX_HOST_TXDMA|BU_RX_TXDMA,
    BU_RX_DMA_CR=BU_H2C_CR|BU_RX_SCHEDULE,
    BU_RX_SCAN_CR=BU_RX_DMA_CR|(1u<<6),
    BU_RX_COEX_CTRL=0x1700, BU_RX_COEX_WRITE=0x1704, BU_RX_COEX_READ=0x1708,
    BU_RX_COEX_READY=1u<<29, BU_RX_RF_GRANT_MASK=0x300, BU_RX_RF_GRANT_LOW=0x100,
    BU_H2C_HEAD=0x244, BU_H2C_TAIL=0x248, BU_H2C_READ=0x24c,
    BU_H2C_INFO=0x254, BU_H2C_RP=0x10d0, BU_H2C_WP=0x10d4,
    BU_H2C_OFFSET=0x20d, BU_H2C_INFO_MODE=1, BU_H2C_INFO_INIT=4,
    BU_H2C_MASK=0x3ffff, BU_H2C_START=0x3fa00, BU_H2C_END=0x3fe00,
    BU_RF_MASK=0xfffff, BU_RF18_TUNE=0x70fff,
};

struct bu_rx_security {
    uint32_t cr,config;
    bool touched;
};

struct bu_rx_fifo {
    uint32_t boundary,mode,offset,map,threshold,cr,pause;
    bool touched;
};

/* The optional trailing byte in the private Netgear station record. */
enum bu_station_cut {
    BU_CUT_NONE, BU_CUT_RX_ONLY, BU_CUT_SECURITY, BU_CUT_DMA, BU_CUT_FIFO,
    BU_CUT_SCAN_ENABLE, BU_CUT_BEACON, BU_CUT_MAC, BU_CUT_BSSID, BU_CUT_GRANT,
    BU_CUT_UNPAUSE, BU_CUT_DMA_BITS, BU_CUT_DMA_PRESERVE, BU_STATION_PRESERVE, BU_STATION_IP,
};

struct bu_ccx_report {
    unsigned format,status,matches,other,short_report,conflicts;
    bool active;
};

struct bu_tx_observation {
    struct bu_ccx_report radio;
    uint64_t submitted_us,completed_us;
    unsigned tag,depth,completion,residue;
    bool usb;
};

struct bu_auth_trace {
    unsigned rx_before,rx_completed,records,bad_length,crc,icv,c2h,subtype;
    unsigned ap_beacons,ap_management,ap_unicast,ap_auth,ap_auth_bad;
    uint64_t elapsed_us;
    enum rtl_cu_station_reply reply;
    uint16_t reply_status;
    bool usb,waiting;
};

struct bu_station {
    struct rtl_cu_station_peer peer;
    struct rtl_cu_station_response reply;
    struct wpa2_handshake handshake;
    struct wpa2_ccmp keys;
    struct bu_auth_trace auth_trace;
    struct bu_ccx_report auth_report;
    struct bu_tx_observation m4_tx,discover_tx,request_tx,request_retry_tx;
    struct bu_tx_observation arp_tx,dns_tx,syn_tx;
    const uint8_t *pmk;
    uint64_t control_return_us,generation;
    unsigned sequence;
    enum bu_station_cut cut;
    bool auth,assoc,m1,m2,m3,m4,leave,keys_erased,desktop;
};

struct bu_dhcp_rx_trace {
    unsigned completions,records,bad_length,c2h,crc,icv;
    unsigned group,directed,group_crc,group_icv,group_hw_decrypted;
    unsigned group_ccmp_reject,group_llc_reject,group_ethernet;
    unsigned directed_ccmp_reject,directed_llc_reject,directed_ethernet;
    unsigned beacons,dtim,dtim_group;
    uint64_t first_dtim_us,last_dtim_us;
};

struct bu_rx_queue_sample {
    uint64_t first,cursor;
    unsigned posted,completed;
    bool failed;
};

struct bu_rx {
    struct xhci_device *device;
    struct xhci_bulk_endpoint ep;
    struct bu_rx_security security;
    struct bu_rx_fifo fifo;
    struct bu_rx_queue_sample startup;
    struct bu_station *station;
    struct bu_dhcp_rx_trace *dhcp_trace;
    uint8_t *buffer;
    uint64_t phys;
    uint32_t rf_grant_saved,rf_grant_mask;
    unsigned slots,posted,completed,consumed,actual[BU_STA_RX_BUFFERS],records,beacons,target,bad;
    size_t frame_offset;
    bool configured,failed,stopping,rf_grant_touched;
};
static struct bu_rx *bu_rx_owner;

static bool bu_rx_preserved_station(const struct bu_rx *rx) {
    return rx->station && (rx->station->cut==BU_STATION_PRESERVE || rx->station->cut==BU_STATION_IP);
}

static bool bu_rf_write(struct xhci_device *d,unsigned path,unsigned reg,uint32_t value) {
    return bu_write(d,path?0xe90:0xc90,4,(reg<<20)|(value&BU_RF_MASK)) && timer_delay_us(13);
}

static bool bu_rf_update(struct xhci_device *d,unsigned reg,uint32_t mask,uint32_t value) {
    uint32_t old;
    return bu_read(d,0x2800+reg*4,4,&old) && (old&BU_RF_MASK)!=BU_RF_MASK &&
           bu_rf_write(d,0,reg,(old&~mask)|value);
}

static bool bu_tune(struct bu_upload *up,unsigned channel) {
    struct xhci_device *d=up->device;
    bool high=channel==161;
    if((!high && channel!=10) || !bu_phy_tx_inhibited(d) || !bu_phy_powered(d) ||
       !wifi_hub_check_port(d,up->hub))return false;
    uint32_t old;
    if(!bu_read(d,0x2860,4,&old) || (old&BU_RF_MASK)==BU_RF_MASK)return false;
    uint32_t channel_bits=(high?0x50d00u:0xc00u)|channel;
    uint32_t tuned=(old&~BU_RF18_TUNE)|channel_bits;
    if(!bu_rf_update(d,0xbe,0x38000,high?0x28000:0) || !bu_rf_update(d,0xdf,1u<<18,0) ||
       !bu_rf_write(d,0,0x18,tuned) || !bu_rf_write(d,1,0x18,tuned) ||
       !bu_rf_update(d,0xb8,1u<<19,0) || !bu_rf_update(d,0xb8,1u<<19,1u<<19))return false;
    uint32_t a,b;
    if(!bu_read(d,0x2860,4,&a) || !bu_read(d,0x2c60,4,&b))return false;
    bool ok=(a&BU_RF_MASK)==(tuned&BU_RF_MASK) && (b&BU_RF_MASK)==(tuned&BU_RF_MASK);
    console_printf("rtl8822bu-tune: channel=%u rf18_a=%x rf18_b=%x matched=%u\n",
        (uint64_t)channel,(uint64_t)a,(uint64_t)b,(uint64_t)ok);
    return ok && bu_phy_tx_inhibited(d);
}

/* 20 MHz, internal front-end, two receive paths. MAC TX/DMA stays disabled. */
static bool bu_rx_baseband(struct xhci_device *d) {
    if(!bu_update(d,0xa80,4,1u<<18,0) || !bu_update(d,0x454,1,0x80,0) ||
       !bu_update(d,0x814,4,0xfc00,15u<<10) || !bu_update(d,0x958,4,31,0) ||
       !bu_update(d,0x860,4,0x1ffe0000,0x96au<<17) || !bu_write(d,0xa24,4,0x384f6577) ||
       !bu_update(d,0xa28,4,0xffff,0x1525) || !bu_update(d,0xcbc,4,0x300,0x200) ||
       !bu_update(d,0x8ac,4,0x003003ff,0) || !bu_update(d,0x8c4,4,1u<<30,1u<<30) ||
       !bu_write(d,0x483,1,0) || !bu_update(d,0x668,4,0x180,0) ||
       !bu_update(d,0x24,4,3u<<20,0) || !bu_write(d,0x55c,1,80) || !bu_write(d,0x638,1,80) ||
       !bu_update(d,0x948,4,3u<<28,2u<<28) || !bu_update(d,0x94c,4,3u<<28,2u<<28))return false;
    for(unsigned path=0;path<=0x200;path+=0x200) {
        uint32_t gain;
        if(!bu_read(d,0xc50+path,4,&gain) || (gain&127)<2 ||
           !bu_write(d,0xc50+path,4,gain-2) || !bu_write(d,0xc50+path,4,gain) ||
           !bu_update(d,0xc20+path,4,1u<<31,1u<<31) || !bu_update(d,0xcb0+path,4,0xffffff,0x745774) ||
           !bu_update(d,0xcb4+path,4,0xff00,0x5700) || !bu_update(d,0xcbc+path,4,0xc3f,0) ||
           !bu_update(d,0xca0+path,4,0xffff,0xa501))return false;
    }
    return bu_update(d,BU_RXPSEL,4,0xff,0) && bu_update(d,BU_RXPSEL,4,0xff,0x33) &&
           bu_write(d,0x82c,4,0x75c97010) && bu_write(d,0x830,4,0x79a0eaac) &&
           bu_write(d,0x838,4,0x87746341);
}

static bool bu_rx_configure(struct bu_rx *rx) {
    struct xhci_device *d=rx->device;
    struct xhci_bulk_endpoint *ep=&rx->ep;
    void *page;
    if(!alloc_frame_zero(&ep->ring_phys,&page))return false;
    ep->ring=page;ep->dci=BU_RX_DCI;ep->cycle=true;ep->packet=512;
    write_link_trb(ep->ring,ep->ring_phys,true);
    const unsigned pages=BU_RX_BYTES/PMM_FRAME_SIZE;
    rx->slots=bu_rx_preserved_station(rx)?BU_STA_RX_BUFFERS:BU_RX_DEPTH;
    uint64_t phys=controller_pages((rx->slots+1)*pages-1);
    if(!phys)return false;
    /* Consecutive 32 KiB aligned buffers cannot cross an xHCI 64 KiB boundary. */
    phys=(phys+BU_RX_BYTES-1)&~(uint64_t)(BU_RX_BYTES-1);
    rx->phys=phys;rx->buffer=controller_cpu(phys);
    if(!rx->buffer)return false;
    zero_bytes(d->input_context,PMM_FRAME_SIZE);
    context_write32(d->input_context,0,1,1u|(1u<<BU_RX_DCI));
    for(unsigned i=0;i<3;i++)context_write32(d->input_context,1,i,context_read32(d->output_context,0,i));
    rtl_cu_bulk_context(d,ep,6,0); /* Linux bulk Average TRB Length. */
    const struct xhci_trb command={.parameter_low=(uint32_t)d->input_context_phys,
        .parameter_high=d->input_context_phys>>32,
        .control=(XHCI_TRB_TYPE_CONFIGURE_ENDPOINT<<10)|((uint32_t)d->slot_id<<24)};
    uint64_t slot=UINT64_MAX;
    rx->configured=submit_command_trb(&command,XHCI_TRB_TYPE_CONFIGURE_ENDPOINT,&slot) && slot==d->slot_id;
    if(slot!=UINT64_MAX && slot!=d->slot_id)xhci.command_failed=true;
    return rx->configured;
}

static uint64_t bu_rx_cursor(const struct bu_rx *rx) {
    const void *context=rx->device->output_context;
    return context_read32(context,BU_RX_DCI,2) |
           (uint64_t)context_read32(context,BU_RX_DCI,3)<<32;
}

static uint64_t bu_rx_td(const struct bu_rx *rx,unsigned ordinal) {
    return rx->ep.ring_phys+(ordinal%BU_RX_RING_TDS)*sizeof(struct xhci_trb);
}

static unsigned bu_rx_budget(const struct bu_rx *rx) {
    unsigned limit=bu_rx_preserved_station(rx)?UINT32_MAX:rx->station?BU_STA_PROBE_TDS:BU_RX_TDS;
    return limit-rx->posted;
}

static bool bu_rx_cursor_matches(const struct bu_rx *rx,uint64_t cursor,unsigned ordinal) {
    bool cycle=!(ordinal/BU_RX_RING_TDS&1u);
    if(cursor==(bu_rx_td(rx,ordinal)|cycle))return true;
    /* Stop can leave the controller at the Link before it toggles DCS. */
    uint64_t link=rx->ep.ring_phys+BU_RX_RING_TDS*sizeof(struct xhci_trb);
    return ordinal && ordinal%BU_RX_RING_TDS==0 && cursor==(link|!cycle);
}

static bool bu_rx_endpoint_verified(const struct bu_rx *rx) {
    const void *context=rx->device->output_context;
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    uint32_t state=context_read32(context,BU_RX_DCI,0),cfg=context_read32(context,BU_RX_DCI,1);
    uint32_t average=context_read32(context,BU_RX_DCI,4);
    uint64_t cursor=bu_rx_cursor(rx);
    bool ok=state==1 && cfg==0x02000036 && average==0 && cursor==(rx->ep.ring_phys|1);
    console_printf("rtl8822bu-rx-endpoint: dci=%u state=%x cfg=%x avg=%x deq=%x verified=%u\n",
        (uint64_t)BU_RX_DCI,(uint64_t)state,(uint64_t)cfg,(uint64_t)average,cursor,(uint64_t)ok);
    return ok;
}

static bool bu_rx_event(struct xhci_device *d,uint8_t dci,uint64_t pointer,uint8_t cc,uint32_t residue,bool ed) {
    struct bu_rx *rx=bu_rx_owner;
    if(!rx || d!=rx->device || dci!=BU_RX_DCI)return false;
    bool owned=rx->completed<rx->posted && pointer==bu_rx_td(rx,rx->completed) && !ed;
    if(rx->stopping && owned && (cc==26 || cc==27 || cc==28))return true;
    if(!owned || (cc!=1 && cc!=13) || residue>BU_RX_BYTES || (cc==1 && residue)) {
        rx->failed=true;
        return true;
    }
    rx->actual[rx->completed%rx->slots]=BU_RX_BYTES-residue;
    rx->completed++;
    return true;
}

static void bu_rx_fill(struct bu_rx *rx) {
    struct xhci_bulk_endpoint *ep=&rx->ep;
    _Static_assert(BU_STA_RX_BUFFERS<BU_RX_RING_TDS,"live RX buffers fit within one ring lap");
    /* Keep completed aggregates intact until their last frame is consumed. */
    while(bu_rx_budget(rx) && rx->posted-rx->completed<BU_RX_DEPTH &&
          rx->posted-rx->consumed<rx->slots) {
        uint64_t phys=rx->phys+(rx->posted%rx->slots)*BU_RX_BYTES;
        const struct xhci_trb trb={.parameter_low=(uint32_t)phys,.parameter_high=phys>>32,
            .status=BU_RX_BYTES,.control=(XHCI_TRB_TYPE_NORMAL<<10)|XHCI_TRB_IOC|XHCI_TRB_ISP};
        struct xhci_trb *entry=&ep->ring[ep->enqueue];
        bool cycle=ep->cycle;
        ring_push_owned(ep->ring,ep->ring_phys,&ep->enqueue,&ep->cycle,&trb,true);
        rx->posted++;
        __atomic_thread_fence(__ATOMIC_RELEASE);
        ((volatile struct xhci_trb *)entry)->control=trb.control|cycle;
        db_write32(rx->device->slot_id,BU_RX_DCI);
        (void)mmio_read32(xhci.db_base+4u*rx->device->slot_id);
    }
}

static void bu_rx_log_queue(const struct bu_rx_queue_sample *sample,const char *phase) {
    console_printf("rtl8822bu-rx-queue: phase=%s request=%u posted=%u pending=%u completed=%u first=%x deq=%x failed=%u\n",
        phase,(uint64_t)BU_RX_BYTES,(uint64_t)sample->posted,(uint64_t)(sample->posted-sample->completed),
        (uint64_t)sample->completed,sample->first,sample->cursor,(uint64_t)sample->failed);
}

static struct bu_rx_queue_sample bu_rx_checkpoint(const struct bu_rx *rx,const char *phase) {
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    const struct bu_rx_queue_sample sample={
        .first=bu_rx_td(rx,rx->completed),.cursor=bu_rx_cursor(rx),
        .posted=rx->posted,.completed=rx->completed,.failed=rx->failed,
    };
    bu_rx_log_queue(&sample,phase);
    return sample;
}

static const char *bu_rx_prequeue(struct bu_upload *up,struct bu_rx *rx) {
    struct xhci_device *d=up->device;
    if(bu_rx_owner || !bu_write(d,BU_TXPAUSE,1,0xff) || !bu_phy_tx_inhibited(d))
        return "pre-firmware-gate";
    bu_out_state(up,"rx-add-before");
    if(!bu_rx_configure(rx))return "endpoint";
    bu_rx_owner=rx;
    bu_out_state(up,"rx-add-after");
    if(!bu_rx_endpoint_verified(rx))return "endpoint-readback";
    bu_rx_fill(rx);
    rx->startup=bu_rx_checkpoint(rx,"pre-firmware");
    return NULL;
}

static void bu_rx_parse(struct bu_rx *rx,unsigned slot) {
    const uint8_t *data=rx->buffer+slot*BU_RX_BYTES;
    size_t length=rx->actual[slot];
    while(length>=24) {
        uint32_t desc=rtl_cu_le32(data),meta=rtl_cu_le32(data+8);
        unsigned prefix=24+8*((desc>>16)&15)+((desc>>24)&3),mpdu=desc&0x3fff;
        if(!mpdu || prefix+mpdu>length){rx->bad++;return;}
        rx->records++;
        const uint8_t *frame=data+prefix;
        if(!(meta&(1u<<28)) && !(desc&0xc000) && mpdu>=40 && (frame[0]&0xfc)==0x80) {
            bool target=false,on_channel=false,valid=true;
            for(unsigned at=36,end=mpdu-4;at<end;) {
                if(end-at<2 || frame[at+1]>end-at-2){valid=false;break;}
                unsigned tag=frame[at],len=frame[at+1];
                if(tag==0 && len==9 && bytes_equal(frame+at+2,(const uint8_t *)"Demers2.4",9))target=true;
                if((tag==3 && len==1) || (tag==61 && len>=1))on_channel|=frame[at+2]==10;
                at+=2+len;
            }
            if(valid) {
                rx->beacons++;
                if(target && on_channel && (!rx->station ||
                   rtl_cu_station_beacon(&rx->station->peer,frame,mpdu-4)))rx->target++;
            }
        }
        size_t used=(prefix+mpdu+7u)&~7u;
        if(used>=length)return;
        data+=used;length-=used;
    }
}

static bool bu_rx_rf_grant_read(struct xhci_device *d,uint32_t *grant) {
    uint32_t ctrl;
    return bu_poll(d,BU_RX_COEX_CTRL,4,BU_RX_COEX_READY,BU_RX_COEX_READY,100,&ctrl) &&
        bu_write(d,BU_RX_COEX_CTRL,4,0x800f0038u) &&
        bu_poll(d,BU_RX_COEX_CTRL,4,BU_RX_COEX_READY,BU_RX_COEX_READY,100,&ctrl) &&
        bu_read(d,BU_RX_COEX_READ,4,grant) && *grant!=0xeaeaeaeau && *grant!=UINT32_MAX;
}

static bool bu_rx_rf_grant_write(struct xhci_device *d,uint32_t grant) {
    uint32_t ctrl,readback;
    return bu_poll(d,BU_RX_COEX_CTRL,4,BU_RX_COEX_READY,BU_RX_COEX_READY,100,&ctrl) &&
        bu_write(d,BU_RX_COEX_WRITE,4,grant) && bu_write(d,BU_RX_COEX_CTRL,4,0xc00f0038u) &&
        bu_rx_rf_grant_read(d,&readback) && readback==grant;
}

static bool bu_rx_scan_guard(struct xhci_device *d) {
    uint32_t cr,pause,grant;
    return bu_read(d,BU_CR,1,&cr) && cr==BU_RX_SCAN_CR &&
        bu_read(d,BU_TXPAUSE,1,&pause) && pause==0xff &&
        bu_rx_rf_grant_read(d,&grant) && (grant&BU_RX_RF_GRANT_MASK)==BU_RX_RF_GRANT_LOW;
}

static bool bu_rx_scan_enable(struct bu_rx *rx) {
    struct xhci_device *d=rx->device;
    uint32_t cr,pause,requested=0;
    bool ready=bu_read(d,BU_CR,1,&cr) && cr==BU_RX_DMA_CR &&
        bu_read(d,BU_TXPAUSE,1,&pause) && pause==0xff && !rx->failed &&
        bu_rx_rf_grant_read(d,&rx->rf_grant_saved);
    if(ready) {
        rx->rf_grant_mask=BU_RX_RF_GRANT_MASK;
        requested=(rx->rf_grant_saved&~BU_RX_RF_GRANT_MASK)|BU_RX_RF_GRANT_LOW;
        rx->rf_grant_touched=requested!=rx->rf_grant_saved;
        ready=(!rx->rf_grant_touched || bu_rx_rf_grant_write(d,requested)) && !rx->failed &&
            bu_write(d,BU_CR,1,BU_RX_SCAN_CR) && bu_rx_scan_guard(d) && !rx->failed;
    }
    console_printf("rtl8822bu-rx-grant: phase=open saved=%x requested=%x verified=%u\n",
        (uint64_t)rx->rf_grant_saved,(uint64_t)requested,(uint64_t)ready);
    return ready;
}

static bool bu_rx_rf_grant_restore(struct bu_rx *rx) {
    if(!rx->rf_grant_touched)return true;
    struct xhci_device *d=rx->device;
    uint32_t current;
    bool restored=bu_rx_rf_grant_read(d,&current) &&
        bu_rx_rf_grant_write(d,(current&~rx->rf_grant_mask)|(rx->rf_grant_saved&rx->rf_grant_mask));
    console_printf("rtl8822bu-rx-grant: phase=restore verified=%u\n",(uint64_t)restored);
    return restored;
}

struct bu_mac_report {
    uint32_t selector;
    unsigned sampled;
    bool selected,restored;
};

/* Change only the report selector byte. Counter, reset, packet filtering,
 * and RX DMA are left alone. Call under the owning station/scan I/O gate. */
static void bu_rx_mac_report(struct xhci_device *d,const uint8_t *selectors,unsigned count,
    uint16_t *counters,struct bu_mac_report *report) {
    uint32_t readback;
    report->selected=bu_read(d,BU_RX_MAC_REPORT+3,1,&report->selector) &&
        !(report->selector&BU_RX_MAC_RESET);
    if(!report->selected)return;
    for(;report->sampled<count;report->sampled++) {
        uint32_t selected=(report->selector&~BU_RX_MAC_SELECTOR)|selectors[report->sampled];
        uint32_t value;
        if(!bu_write(d,BU_RX_MAC_REPORT+3,1,selected) ||
           !bu_read(d,BU_RX_MAC_REPORT,4,&value) || value>>24!=selected)break;
        counters[report->sampled]=(uint16_t)value;
    }
    report->restored=bu_write(d,BU_RX_MAC_REPORT+3,1,report->selector) &&
        bu_read(d,BU_RX_MAC_REPORT+3,1,&readback) && readback==report->selector;
}

static bool bu_rx_mac_sample(const struct bu_rx *rx,const char *sample) {
    struct xhci_device *d=rx->device;
    /* RTL8822B legacy MAC report selectors: CCK and OFDM good/FCS error. */
    static const uint8_t selectors[]={0x30,0x00,0x40,0x10};
    uint32_t cr,pause;
    uint16_t counters[sizeof selectors]={0};
    struct bu_mac_report report={0};
    bool gated=bu_read(d,BU_CR,1,&cr) && cr==BU_RX_SCAN_CR &&
        bu_read(d,BU_TXPAUSE,1,&pause) && pause==0xff;
    if(gated)bu_rx_mac_report(d,selectors,sizeof selectors,counters,&report);
    console_printf("rtl8822bu-rx-mac: sample=%s cck_ok=%u ofdm_ok=%u cck_error=%u ofdm_error=%u sampled=%u selector=%x restored=%u\n",
        sample,(uint64_t)counters[0],(uint64_t)counters[1],(uint64_t)counters[2],(uint64_t)counters[3],
        (uint64_t)report.sampled,(uint64_t)report.selector,(uint64_t)report.restored);
    /* An unavailable counter is optional. Once written, the selector must
     * be restored before continuing to sample receive traffic. */
    return gated && (!report.selected || report.restored);
}

static bool bu_rx_observe(const struct bu_rx *rx,const char *sample) {
    struct xhci_device *d=rx->device;
    uint32_t cck_cca,ofdm_cca,cck_crc,ofdm_crc,ht_crc,vht_crc;
    uint32_t dma_queue,dma_status,dma_pointer,packet_count;
    /* rtw88 reads these PHY counters before resetting them. Keep both
     * observations read-only so the collector can compute the deltas. */
    if(!bu_read(d,0xfcc,4,&cck_cca) || !bu_read(d,0xf08,4,&ofdm_cca) ||
       !bu_read(d,0xf04,4,&cck_crc) || !bu_read(d,0xf14,4,&ofdm_crc) ||
       !bu_read(d,0xf10,4,&ht_crc) || !bu_read(d,0xf0c,4,&vht_crc) ||
       !bu_read(d,0x284,4,&dma_queue) || !bu_read(d,0x288,4,&dma_status) ||
       !bu_read(d,0x28c,4,&dma_pointer) || !bu_read(d,0x2b0,4,&packet_count)) {
        console_printf("rtl8822bu-rx-observe: sample=%s ok=0\n",sample);
        return false;
    }
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    unsigned state=context_read32(d->output_context,BU_RX_DCI,0)&7;
    uint64_t cursor=bu_rx_cursor(rx);
    unsigned pending=rx->posted-rx->completed;
    uint64_t expected=bu_rx_td(rx,rx->completed);
    console_printf("rtl8822bu-rx-phy: sample=%s cca_cck=%u cca_ofdm=%u crc_cck=%x crc_ofdm=%x crc_ht=%x crc_vht=%x\n",
        sample,(uint64_t)(cck_cca&0xffff),(uint64_t)(ofdm_cca>>16),(uint64_t)cck_crc,
        (uint64_t)ofdm_crc,(uint64_t)ht_crc,(uint64_t)vht_crc);
    console_printf("rtl8822bu-rx-dma: sample=%s queue=%x status=%x pointer=%x packets=%x\n",
        sample,(uint64_t)dma_queue,(uint64_t)dma_status,(uint64_t)dma_pointer,(uint64_t)packet_count);
    console_printf("rtl8822bu-rx-xhci: sample=%s state=%u dequeue=%x trb=%x pending=%u completed=%u\n",
        sample,(uint64_t)state,cursor,pending?expected:0,(uint64_t)pending,(uint64_t)rx->completed);
    return true;
}

static const char *bu_rx_window(struct bu_rx *rx) {
    if(!bu_rx_mac_sample(rx,"before"))return "rx-mac-observe";
    if(!bu_rx_observe(rx,"before"))return "rx-observe";
    if(rx->failed)return "rx-event";
    unsigned starting_completed=rx->completed;
    uint64_t start=timer_monotonic_us();
    uint64_t next_check=start+50000u;
    bool guarded=true;
    /* Exclude startup and opening completions. Keep still-owned TDs posted. */
    rx->consumed=rx->completed;
    bu_rx_fill(rx);
    bu_rx_checkpoint(rx,"scan");
    for(unsigned spin=0;spin<XHCI_TRANSFER_TIMEOUT && !rx->failed;spin++) {
        struct xhci_trb event;
        if(poll_event(&event))dispatch_transfer_event(&event);
        if(rx->failed)break;
        if(rx->consumed<rx->completed) {
            __atomic_thread_fence(__ATOMIC_ACQUIRE);
            while(rx->consumed<rx->completed) {
                bu_rx_parse(rx,rx->consumed%rx->slots);
                rx->consumed++;
            }
            if(rx->target || rx->completed==BU_RX_TDS)break;
            bu_rx_fill(rx);
        }
        if((spin&255u)==0) {
            uint64_t now=timer_monotonic_us();
            if(now-start>=600000u || device_removed(rx->device))break;
            if(now>=next_check) {
                guarded=bu_rx_scan_guard(rx->device);
                if(!guarded)break;
                next_check=now+50000u;
            }
        }
        __asm__ volatile("pause");
    }
    uint64_t elapsed=timer_monotonic_us()-start;
    unsigned in_window=rx->completed;
    guarded=guarded && !device_removed(rx->device) && bu_rx_scan_guard(rx->device);
    console_printf("rtl8822bu-rx-grant: phase=close verified=%u\n",(uint64_t)guarded);
    bool observed=guarded && bu_rx_observe(rx,"after") && bu_rx_mac_sample(rx,"after");
    console_printf("rtl8822bu-rx-window: elapsed_us=%u completed=%u closing=%u startup=%u observed=%u\n",
        elapsed,(uint64_t)(in_window-starting_completed),(uint64_t)(rx->completed-in_window),
        (uint64_t)starting_completed,(uint64_t)observed);
    return rx->failed?"rx-event":!guarded?"rx-transmit-inhibit":!observed?"rx-observe":rx->target?NULL:"no-target";
}

static bool bu_rx_preserve_dma(const struct bu_rx *rx) {
    return rx->station && (rx->station->cut==BU_CUT_DMA_PRESERVE || bu_rx_preserved_station(rx));
}

static bool bu_rx_enable_security(struct bu_upload *up,const struct bu_rx *rx,struct bu_rx_security *saved) {
    struct xhci_device *d=up->device;
    bool preserve=bu_rx_preserve_dma(rx);
    uint32_t after=0,config=0,pause=0,rcr=0;
    bool permitted=wifi_hub_check_port(d,up->hub) && bu_read(d,BU_CR,2,&saved->cr) &&
        (saved->cr&0xff)==(preserve?BU_RX_DMA_CR:BU_RX_CR) && !(saved->cr&BU_RX_SEC_ENABLE) &&
        bu_read(d,BU_TXPAUSE,1,&pause) && pause==0xff &&
        bu_read(d,BU_RX_SECCFG,2,&saved->config) && saved->config!=0xffff &&
        bu_read(d,0x608,4,&rcr) && rcr==BU_RX_RCR && !rx->failed;
    bool changed=false;
    if(permitted) {
        /* Linux enables the engine, applies its policy, then reloads RCR.
         * Preserve the low CR byte and keep all TX paused. */
        saved->touched=true;
        uint32_t enabled=saved->cr|BU_RX_SEC_ENABLE;
        changed=(preserve?bu_write(d,BU_CR+1,1,enabled>>8):bu_write(d,BU_CR,2,enabled)) &&
            bu_write(d,BU_RX_SECCFG,2,saved->config|BU_RX_SEC_POLICY) &&
            bu_write(d,0x608,4,rcr) &&
            bu_read(d,BU_CR,2,&after) && after==enabled &&
            bu_read(d,BU_RX_SECCFG,2,&config) && config==(saved->config|BU_RX_SEC_POLICY) &&
            bu_read(d,BU_TXPAUSE,1,&pause) && pause==0xff &&
            bu_read(d,0x608,4,&rcr) && rcr==BU_RX_RCR && !rx->failed;
    }
    console_printf("rtl8822bu-rx-security: eligible=1 before=%x after=%x cfg_before=%x cfg_after=%x pause=%x rcr=%x verified=%u\n",
        (uint64_t)saved->cr,(uint64_t)after,(uint64_t)saved->config,(uint64_t)config,
        (uint64_t)pause,(uint64_t)rcr,(uint64_t)changed);
    return changed;
}

static bool bu_rx_write_dma(struct bu_rx *rx,uint32_t before);

static bool bu_rx_prepare_dma(struct bu_upload *up,struct bu_rx *rx,const struct bu_rx_security *security) {
    struct xhci_device *d=up->device;
    uint32_t before=0,after=0,config=0,pause=0;
    uint32_t expected=(security->cr&0xff00)|BU_RX_SEC_ENABLE|BU_RX_DMA_CR;
    bool changed=wifi_hub_check_port(d,up->hub) &&
        bu_read(d,BU_CR,2,&before) && before==(security->cr|BU_RX_SEC_ENABLE) &&
        bu_read(d,BU_TXPAUSE,1,&pause) && pause==0xff && !rx->failed &&
        bu_rx_write_dma(rx,before) && bu_read(d,BU_CR,2,&after) && after==expected &&
        bu_read(d,BU_TXPAUSE,1,&pause) && pause==0xff &&
        bu_read(d,BU_RX_SECCFG,2,&config) && config==(security->config|BU_RX_SEC_POLICY) &&
        !rx->failed;
    console_printf("rtl8822bu-rx-dma-enable: before=%x after=%x cfg=%x pause=%x verified=%u\n",
        (uint64_t)before,(uint64_t)after,(uint64_t)config,(uint64_t)pause,(uint64_t)changed);
    return changed;
}

static bool bu_rx_fifo_read(struct xhci_device *d,struct bu_rx_fifo *f,const char *phase) {
    bool ok=bu_read(d,0x11c,4,&f->boundary) && bu_read(d,0x290,1,&f->mode) &&
        bu_read(d,0x20c,2,&f->offset) && bu_read(d,0x10c,2,&f->map) &&
        bu_read(d,BU_RX_AGG_TH,4,&f->threshold) && bu_read(d,BU_CR,2,&f->cr) &&
        bu_read(d,BU_TXPAUSE,1,&f->pause);
    console_printf("rtl8822bu-rx-fifo: phase=%s boundary=%x mode=%x offset=%x map=%x threshold=%x cr=%x pause=%x read=%u\n",
        phase,(uint64_t)f->boundary,(uint64_t)f->mode,(uint64_t)f->offset,(uint64_t)f->map,
        (uint64_t)f->threshold,(uint64_t)f->cr,(uint64_t)f->pause,(uint64_t)ok);
    return ok;
}

static bool bu_rx_fifo_match(const struct bu_rx_fifo *f,uint32_t map,uint32_t threshold) {
    return f->boundary==BU_RX_FIFO_END && f->mode==BU_RX_USB_MODE && f->offset==0x8200 &&
        f->map==map && f->threshold==threshold;
}

static bool bu_rx_fifo_write(struct xhci_device *d,uint32_t map,uint32_t threshold) {
    /* USB v1 aggregation control: queue bit, USB high byte, then size/timer. */
    return bu_write(d,0x10c,1,map&0xff) && bu_write(d,BU_RX_AGG_TH+3,1,threshold>>24) &&
        bu_write(d,BU_RX_AGG_TH,2,threshold&0xffff);
}

static bool bu_rx_fifo_control(struct xhci_device *d,struct bu_rx_fifo *saved) {
    const uint32_t map=BU_RX_DMA_MAP|BU_RX_ARB;
    if(!bu_rx_fifo_read(d,saved,"entry") || (saved->threshold&0x7fff0000u) ||
       !bu_rx_fifo_match(saved,saved->map,saved->threshold) || (saved->map&~BU_RX_AGG_ENABLE)!=map ||
       (saved->cr&0xff)!=BU_RX_DMA_CR || saved->pause!=0xff)return false;
    saved->touched=true;
    struct bu_rx_fifo f={0};
    return bu_rx_fifo_write(d,map,BU_RX_AGG_SCAN) && bu_rx_fifo_read(d,&f,"control") &&
        bu_rx_fifo_match(&f,map,BU_RX_AGG_SCAN) && f.cr==saved->cr && f.pause==0xff;
}

static bool bu_rx_fifo_restore(struct xhci_device *d,const struct bu_rx_fifo *saved) {
    if(!saved->touched)return true;
    struct bu_rx_fifo f={0};
    bool restored=bu_rx_fifo_write(d,saved->map,saved->threshold) &&
        bu_rx_fifo_read(d,&f,"restore") && bu_rx_fifo_match(&f,saved->map,saved->threshold) &&
        !(f.cr&0xff) && f.pause==0xff;
    console_printf("rtl8822bu-rx-fifo-restore: verified=%u\n",(uint64_t)restored);
    return restored;
}

static bool bu_rx_restore_security(struct xhci_device *d,const struct bu_rx_security *saved) {
    if(!saved->touched)return true;
    uint32_t cr=0,config=0;
    bool ctrl=bu_write(d,BU_CR+1,1,saved->cr>>8) &&
        bu_read(d,BU_CR,2,&cr) && cr==(saved->cr&0xff00);
    bool policy=bu_write(d,BU_RX_SECCFG,2,saved->config) &&
        bu_read(d,BU_RX_SECCFG,2,&config) && config==saved->config;
    console_printf("rtl8822bu-rx-security-restore: cr=%x cfg=%x verified=%u\n",
        (uint64_t)cr,(uint64_t)config,(uint64_t)(ctrl && policy));
    return ctrl && policy;
}

static bool bu_rx_stop(struct bu_rx *rx) {
    struct xhci_device *d=rx->device;
    if(!rx->configured)return !xhci.command_failed;
    uint64_t slot=UINT64_MAX;
    rx->stopping=true;
    bool ok=submit_command(XHCI_TRB_TYPE_STOP_ENDPOINT,((uint32_t)d->slot_id<<24)|(BU_RX_DCI<<16),&slot);
    rx->stopping=false;
    if(!ok || slot!=d->slot_id)return false;
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    uint64_t cursor=bu_rx_cursor(rx);
    uint64_t next=bu_rx_td(rx,rx->posted),oldest=bu_rx_td(rx,rx->completed);
    bool verified=(context_read32(d->output_context,BU_RX_DCI,0)&7)==3 &&
           (bu_rx_cursor_matches(rx,cursor,rx->completed) || bu_rx_cursor_matches(rx,cursor,rx->posted));
    /* Preserve the original observation across rolling log truncation, using
     * the startup cursor and counts captured before firmware touched the ring. */
    if(rx->station && rx->station->desktop && rx->startup.first)
        bu_rx_log_queue(&rx->startup,"retained-pre-firmware");
    console_printf("rtl8822bu-rx-stop: deq=%x oldest=%x next=%x pending=%u verified=%u\n",
        cursor,oldest,next,(uint64_t)(rx->posted-rx->completed),(uint64_t)verified);
    if(bu_rx_preserved_station(rx))
        console_printf("rtl8822bu-rx-wrap: posted=%u completed=%u producer_laps=%u completed_laps=%u stopped=%u\n",
            (uint64_t)rx->posted,(uint64_t)rx->completed,(uint64_t)(rx->posted/BU_RX_RING_TDS),
            (uint64_t)(rx->completed/BU_RX_RING_TDS),(uint64_t)verified);
    return verified;
}

static bool bu_rx_cr_verified(struct xhci_device *d,uint32_t expected) {
    uint32_t cr,pause;
    return bu_read(d,BU_CR,1,&cr) && cr==expected && !(cr&0x40) &&
           bu_read(d,BU_TXPAUSE,1,&pause) && pause==0xff;
}

static const char *bu_h2c_status(struct xhci_device *d,uint32_t *raw) {
    if(!bu_read(d,BU_H2C_STATUS,4,raw))return "io-error";
    /* Linux reads 0xea in all four lanes even during successful RX.
     * The high bit of that USB readback is not queue-full evidence. */
    return *raw==0xeaeaeaeau || *raw==UINT32_MAX?"unavailable":"data";
}

static bool bu_h2c_reset_status(struct xhci_device *d) {
    uint32_t before=0,after=0;
    const char *pre=bu_h2c_status(d,&before);
    /* Match Linux's constant write without feeding the read value back. */
    bool written=bu_write(d,BU_H2C_STATUS,4,BU_H2C_FULL);
    const char *post=bu_h2c_status(d,&after);
    console_printf("rtl8822bu-h2c-reset: before=%x pre=%s written=%u after=%x post=%s\n",
        (uint64_t)before,pre,(uint64_t)written,(uint64_t)after,post);
    return written;
}

static bool bu_h2c_configure(struct xhci_device *d) {
    if(!bu_update(d,BU_H2C_HEAD,4,BU_H2C_MASK,BU_H2C_START) ||
       !bu_update(d,BU_H2C_READ,4,BU_H2C_MASK,BU_H2C_START) ||
       !bu_update(d,BU_H2C_TAIL,4,BU_H2C_MASK,BU_H2C_END) ||
       !bu_update(d,BU_H2C_INFO,1,3,BU_H2C_INFO_MODE) ||
       !bu_update(d,BU_H2C_INFO,1,0,BU_H2C_INFO_INIT) ||
       !bu_update(d,BU_H2C_OFFSET,1,0,0x80))return false;

    uint32_t head=0,read=0,tail=0,info=0,offset=0;
    bool ready=bu_read(d,BU_H2C_HEAD,4,&head) && bu_read(d,BU_H2C_READ,4,&read) &&
        bu_read(d,BU_H2C_TAIL,4,&tail) && bu_read(d,BU_H2C_OFFSET,1,&offset) &&
        bu_poll(d,BU_H2C_INFO,1,3|BU_H2C_INFO_INIT,BU_H2C_INFO_MODE,100,&info) &&
        (head&BU_H2C_MASK)==BU_H2C_START && (read&BU_H2C_MASK)==BU_H2C_START &&
        (tail&BU_H2C_MASK)==BU_H2C_END && (offset&0x82)==0x82;
    console_printf("rtl8822bu-h2c-config: head=%x read=%x tail=%x info=%x offset=%x verified=%u\n",
        (uint64_t)head,(uint64_t)read,(uint64_t)tail,(uint64_t)info,(uint64_t)offset,(uint64_t)ready);
    return ready;
}

static const char *bu_rx_admit(struct xhci_device *d,uint32_t command_cr) {
    uint32_t cr,llt;
    /* Match queue setup order while MAC TX is disabled and TXPAUSE is held. */
    if(!bu_phy_tx_inhibited(d) || !bu_write(d,0x10c,2,BU_RX_DMA_MAP) ||
       !bu_write(d,BU_CR,1,0) || !bu_write(d,BU_CR,1,command_cr) ||
       !bu_rx_cr_verified(d,command_cr))return "rx-enable";
    if(!bu_h2c_reset_status(d))return "h2c-status-write";
    if(!bu_update(d,0x10c,1,0,BU_RX_ARB))return "rx-enable";
    static const uint16_t pages[]={0x40,0x40,0x40,0,0x70b};
    for(unsigned i=0;i<sizeof pages/sizeof pages[0];i++)
        if(!bu_write(d,0x230+4*i,2,pages[i]))return "rx-pages";
    if(!bu_update(d,0x22c,4,0,1u<<31) || !bu_write(d,0x204,2,0x7cc) ||
       !bu_update(d,0x422,1,0,0x10) || !bu_write(d,0x424,2,0x7cc) ||
       !bu_write(d,0x206,2,0x7cc) || !bu_write(d,0x456,2,0x7cc) ||
       !bu_write(d,0x11c,4,BU_RX_FIFO_END))return "rx-pages";
    if(!bu_update(d,BU_RX_LLT,1,0xf0,0x30) || !bu_write(d,BU_RX_LLT+3,1,3) ||
       !bu_update(d,BU_H2C_OFFSET,1,0,2) || !bu_update(d,BU_RX_LLT,1,0,1) ||
       !bu_poll(d,BU_RX_LLT,4,1,0,100,&llt) || !bu_write(d,BU_CR+3,1,0))return "rx-llt";
    if(!bu_h2c_configure(d))return "h2c-config";

    /* Use the measured Linux MAC filter with PHY status and FCS appended.
     * The parser still counts only the selected channel's target beacon. */
    if(!bu_update(d,BU_BCN,1,0x1c,8) || !bu_write(d,0x6a0,4,BU_RX_FILTER0) ||
       !bu_write(d,0x6a4,2,BU_RX_FILTER2) || !bu_write(d,0x608,4,BU_RX_RCR) ||
       !bu_write(d,0x60c,1,0x18) || !bu_write(d,0x60f,1,4) ||
       !bu_update(d,0x115,1,15,15) || !bu_update(d,0x7d4,4,3u<<8,0) ||
       !bu_write(d,0x290,1,BU_RX_USB_MODE) || !bu_update(d,0x20c,2,0,1u<<9))return "rx-filter";
    uint32_t pause,map,rcr,map0,map2,mode;
    if(!bu_read(d,BU_CR,1,&cr) || !bu_read(d,BU_TXPAUSE,1,&pause) || !bu_read(d,0x10c,2,&map) ||
       !bu_read(d,0x608,4,&rcr) || !bu_read(d,0x6a0,4,&map0) || !bu_read(d,0x6a4,2,&map2) ||
       !bu_read(d,0x290,1,&mode))return "rx-readback";
    console_printf("rtl8822bu-rx-admission: cr=%x pause=%x map=%x llt=%x rcr=%x map0=%x map2=%x mode=%x\n",
        (uint64_t)cr,(uint64_t)pause,(uint64_t)map,(uint64_t)llt,(uint64_t)rcr,(uint64_t)map0,(uint64_t)map2,(uint64_t)mode);
    return cr==command_cr && pause==0xff && map==(BU_RX_DMA_MAP|BU_RX_ARB) && rcr==BU_RX_RCR &&
           map0==BU_RX_FILTER0 && map2==BU_RX_FILTER2 && mode==0x1e?NULL:"rx-readback";
}

static bool bu_h2c_cursor_valid(uint32_t wp,uint32_t rp) {
    return wp>=BU_H2C_START && wp<BU_H2C_END &&
           rp>=BU_H2C_START && rp<BU_H2C_END && !((wp|rp)&3);
}

static bool bu_h2c_cursor(struct xhci_device *d,uint32_t *wp,uint32_t *rp) {
    if(!bu_read(d,BU_H2C_WP,4,wp) || !bu_read(d,BU_H2C_RP,4,rp))return false;
    *wp&=BU_H2C_MASK;*rp&=BU_H2C_MASK;
    return bu_h2c_cursor_valid(*wp,*rp);
}

static bool bu_h2c_wait_drain(struct xhci_device *d,uint32_t before,uint32_t *wp,uint32_t *rp) {
    for(unsigned i=0;i<20;i++) {
        if(!bu_h2c_cursor(d,wp,rp))break;
        if(*wp==*rp && *wp!=before)return true;
        if(!timer_delay_us(1000))break;
    }
    return false;
}

/* Fixed RFE3 board data from the Linux USB reference. */
static const uint8_t bu_h2c_phydm[32]={1,0xff,0x11,0,16,0,1,0,3,2,3,0x33};

static const char *bu_h2c_commands(struct bu_upload *up,uint32_t command_cr) {
    struct xhci_device *d=up->device;
    uint32_t wp=0,rp=0;
    bool empty=bu_h2c_cursor(d,&wp,&rp) && wp==BU_H2C_START && rp==wp;
    console_printf("rtl8822bu-h2c-queue: wp=%x rp=%x empty=%u\n",
        (uint64_t)wp,(uint64_t)rp,(uint64_t)empty);
    if(!empty)return "queue-entry";

    /* Linux rtw88 USB trace on this firmware and RFE3 board. The zero-filled
     * fixed-size payload carries the general reserved-page offset and PHYDM
     * cut, antenna masks and 2T2R capability. */
    static const uint8_t general[32]={1,0xff,0x0d,0,12,0,0,0,0,0,0x30,0};
    const uint8_t *const packets[]={general,bu_h2c_phydm};
    for(unsigned i=0;i<sizeof packets/sizeof packets[0];i++) {
        if(!bu_rx_cr_verified(d,command_cr))return "command-gate";
        uint64_t start=timer_monotonic_us();
        bool ok=bu_send(up,packets[i],sizeof general,"h2c-after");
        console_printf("rtl8822bu-h2c-command: id=%x seq=%u out=%u elapsed_us=%u\n",
            (uint64_t)packets[i][2],(uint64_t)i,(uint64_t)ok,timer_monotonic_us()-start);
        if(!ok) {
            uint32_t txdma=0,h2cq=0;
            bool cursors=bu_h2c_cursor(d,&wp,&rp);
            bool dma_valid=bu_read(d,0x210,4,&txdma);
            const char *status=bu_h2c_status(d,&h2cq);
            console_printf("rtl8822bu-h2c-out-device: wp=%x rp=%x valid=%u dma=%x dv=%u h2cq=%x status=%s\n",
                (uint64_t)wp,(uint64_t)rp,(uint64_t)cursors,(uint64_t)txdma,(uint64_t)dma_valid,
                (uint64_t)h2cq,status);
            return "command-out";
        }
    }
    bool drained=bu_h2c_wait_drain(d,BU_H2C_START,&wp,&rp);
    console_printf("rtl8822bu-h2c-drain: wp=%x rp=%x advanced=%u drained=%u\n",
        (uint64_t)wp,(uint64_t)rp,(uint64_t)(wp!=BU_H2C_START),(uint64_t)drained);
    return drained?NULL:"queue-drain";
}

#include "xhci_rtl8822bu_station.inc"

static bool bu_rx_trace_dma(enum bu_station_cut cut) {
    return cut==BU_CUT_DMA || cut==BU_CUT_DMA_BITS || cut==BU_CUT_DMA_PRESERVE ||
        cut==BU_STATION_PRESERVE || cut==BU_STATION_IP;
}

/* Adjacent samples bracket the writes in the DMA diagnostics. */
static bool bu_h2c_trace(struct bu_rx *rx,const char *phase) {
    uint32_t wp=0,rp=0;
    bool queued=bu_station_prime_rx(rx);
    unsigned before=rx->posted-rx->completed;
    bool wp_read=queued && bu_read(rx->device,BU_H2C_WP,4,&wp);
    bool rp_read=wp_read && bu_read(rx->device,BU_H2C_RP,4,&rp);
    bool valid=rp_read && bu_h2c_cursor_valid(wp&BU_H2C_MASK,rp&BU_H2C_MASK);
    bool full=queued && bu_station_prime_rx(rx);
    console_printf("rtl8822bu-h2c-trace: phase=%s wp_raw=%x rp_raw=%x wp_read=%u rp_read=%u valid=%u rx_before=%u rx_after=%u\n",
        phase,(uint64_t)wp,(uint64_t)rp,(uint64_t)wp_read,(uint64_t)rp_read,(uint64_t)valid,
        (uint64_t)before,(uint64_t)(rx->posted-rx->completed));
    return rp_read && full;
}

static bool bu_rx_write_dma(struct bu_rx *rx,uint32_t before) {
    struct xhci_device *d=rx->device;
    if(bu_rx_preserve_dma(rx))return (before&0xff)==BU_RX_DMA_CR;
    if(!rx->station || rx->station->cut!=BU_CUT_DMA_BITS)return bu_write(d,BU_CR,1,BU_RX_DMA_CR);
    static const struct {
        uint8_t mask;
        const char *phase;
    } steps[]={
        {BU_RX_HOST_TXDMA,"dma-bit0"},
        {BU_RX_TXDMA,"dma-bit2"},
        {BU_RX_SCHEDULE,"dma-bit5"},
    };
    uint32_t desired=before;
    for(unsigned i=0;i<sizeof steps/sizeof steps[0];i++) {
        desired|=steps[i].mask;
        uint32_t actual=0;
        bool verified=bu_write(d,BU_CR,1,desired&0xff) &&
            bu_read(d,BU_CR,2,&actual) && actual==desired;
        console_printf("rtl8822bu-dma-bit: phase=%s cr=%x verified=%u\n",
            steps[i].phase,(uint64_t)actual,(uint64_t)verified);
        if(!verified || !bu_h2c_trace(rx,steps[i].phase))return false;
    }
    return true;
}

static const char *bu_h2c_initialize(struct bu_upload *up,struct bu_rx *rx,uint32_t command_cr) {
    struct xhci_device *d=up->device;
    bool preserve=bu_rx_preserve_dma(rx);
    const char *failure=bu_h2c_commands(up,command_cr);
    bool control_ok=failure || !rx->station || rx->station->cut || bu_station_early_control(up,rx);
    if(!failure && rx->station && bu_rx_trace_dma(rx->station->cut) &&
       !bu_h2c_trace(rx,"startup-drained"))return "h2c-trace";
    bool restored=preserve?bu_rx_cr_verified(d,command_cr):
        bu_write(d,BU_CR,1,BU_RX_CR) && bu_rx_cr_verified(d,BU_RX_CR);
    if(preserve)
        console_printf("rtl8822bu-dma-preserve: command_cr=%x verified=%u\n",
            (uint64_t)command_cr,(uint64_t)restored);
    console_printf("rtl8822bu-h2c: result=%s rx_only_restored=%u\n",
        failure?failure:!control_ok?"early-control":restored?"ready":"restore",(uint64_t)(restored && !preserve));
    if(failure || !restored)return "firmware-command";
    return control_ok?NULL:"early-control";
}

static const char *bu_receive(struct bu_upload *up,struct bu_rx *rx) {
    struct xhci_device *d=up->device;
    enum bu_station_cut cut=rx->station?rx->station->cut:BU_CUT_NONE;
    bool trace=bu_rx_trace_dma(cut);
    bool preserve=bu_rx_preserve_dma(rx);
    uint32_t command_cr=preserve?BU_RX_DMA_CR:BU_H2C_CR;
    if(rx->failed)return "rx-startup-event";
    if(!bu_tune(up,161) || !bu_rx_baseband(d) || !bu_tune(up,10))return "channel";
    const char *failure=rx->failed?"rx-startup-event":bu_rx_admit(d,command_cr);
    if(!failure)failure=bu_h2c_initialize(up,rx,command_cr);
    if(!failure && cut==BU_CUT_RX_ONLY)return bu_station_probe(up,rx,"rx-only",BU_RX_CR,0xff);
    if(!failure && trace && !bu_h2c_trace(rx,preserve?"dma-held":"rx-only"))return "h2c-trace";
    if(!failure && !bu_rx_enable_security(up,rx,&rx->security))failure="rx-security";
    if(!failure && cut==BU_CUT_SECURITY)return bu_station_probe(up,rx,"security",BU_RX_CR,0xff);
    if(!failure && trace && !bu_h2c_trace(rx,"security"))return "h2c-trace";
    if(!failure && !bu_rx_prepare_dma(up,rx,&rx->security))failure="rx-dma-enable";
    if(!failure && trace) {
        if(!bu_h2c_trace(rx,"dma"))return "h2c-trace";
        if(bu_rx_preserved_station(rx)) {
            failure=bu_station_control(up,rx,cut==BU_STATION_IP?"preserve-ip":"preserve-assoc",BU_RX_DMA_CR,0xff);
            if(failure)return failure;
        } else {
            const char *phase=cut==BU_CUT_DMA_BITS?"dma-bits":preserve?"dma-preserve":"dma";
            return bu_station_probe(up,rx,phase,BU_RX_DMA_CR,0xff);
        }
    }
    if(!failure && !bu_rx_fifo_control(d,&rx->fifo))failure="rx-fifo-control";
    if(!failure && cut==BU_CUT_FIFO)return bu_station_probe(up,rx,"fifo",BU_RX_DMA_CR,0xff);
    if(!failure && rx->station && !bu_station_prepare(up,rx))failure="station-prepare";
    if(!failure && !bu_rx_scan_enable(rx))failure="rx-transmit-inhibit";
    if(failure)return failure;
    if(cut==BU_CUT_SCAN_ENABLE)return bu_station_probe(up,rx,"scan-enable",BU_RX_SCAN_CR,0xff);
    console_write("rtl8822bu-rx-progress: sampling channel 10 with four prequeued bulk-IN requests\n");
    failure=bu_rx_window(rx);
    if(failure)return failure;
    if(cut==BU_CUT_BEACON)return bu_station_probe(up,rx,"beacon",BU_RX_SCAN_CR,0xff);
    if(cut!=BU_CUT_NONE && !bu_rx_preserved_station(rx))return bu_station_radio(up,rx);
    return rx->station && !rx->station->desktop?bu_station_exchange(up,rx):NULL;
}

static bool bu_rx_finish(struct bu_rx *rx,const char *failure) {
    if(!rx->configured)return true;
    struct xhci_device *d=rx->device;
    bool gated=bu_write(d,BU_CR,1,0) && bu_phy_reassert_tx_pause(d,"retire");
    bool stopped=bu_rx_stop(rx);
    bool grant_restored=!rx->rf_grant_touched || (gated && stopped && bu_rx_rf_grant_restore(rx));
    bool fifo_restored=!rx->fifo.touched || (gated && stopped && bu_rx_fifo_restore(d,&rx->fifo));
    bool restored=bu_rx_restore_security(d,&rx->security);
    bu_rx_owner=NULL;
    console_printf("rtl8822bu-rx: result=%s posted=%u completed=%u records=%u beacons=%u target=%u bad=%u gated=%u stopped=%u\n",
        failure?failure:"ready",(uint64_t)rx->posted,(uint64_t)rx->completed,(uint64_t)rx->records,
        (uint64_t)rx->beacons,(uint64_t)rx->target,(uint64_t)rx->bad,(uint64_t)gated,(uint64_t)stopped);
    return gated && stopped && grant_restored && fifo_restored && restored;
}
