/* One early-boot network provider. The stack constructs and checks DHCP.
 * The provider owns all 802.11 framing and keeps keys and cleartext out of
 * the STA arena. Polling never recursively calls the guarded radio service. */
#include <srvros/net.h>
#include <srvros/net_device.h>

static struct {
    bool requested,registered,admitted,configured,cleared,retired;
    unsigned discover,offer,request,ack,end,reject,received,delivered;
} lease;
static struct net_bounded_probe lease_probe;
static uint8_t lease_frame[NET_DEVICE_FRAME_MAX],lease_plain[WPA2_CCMP_DATA_MAX];
static const uint8_t lease_snap[]={0xaa,0xaa,3,0,0,0,8,0};

static bool lease_current(void *ctx,uint64_t epoch) {
    const struct sta_link *l=&link_result;
    return ctx==&secret.wire.data && epoch==1 && l->active && l->data_mode &&
        !l->data_fault && !l->repeat_m3 && !l->peer_exit && !l->blocked_stage;
}

static bool lease_idle(void *ctx,uint64_t epoch) {
    return lease_current(ctx,epoch) && !secret.wire.data.tx_size &&
        link_result.data_tx==link_result.data_released;
}

static bool lease_link(void *ctx,struct net_device_link *link) {
    *link=(struct net_device_link){.up=lease_current(ctx,1)};
    return true;
}

static bool lease_send(void *ctx,const uint8_t *f,uint16_t n) {
    static const uint8_t broadcast[]={255,255,255,255,255,255};
    static const uint8_t ports[]={0,68,0,67};
    struct sta_data *a=ctx;
    const struct sta_link *l=&link_result;
    if(!lease_idle(ctx,1) || l->data_tx>=STA_LEASE_TX_MAX || !f || n!=STA_LEASE_PLAIN+6 ||
       !bytes_equal(f,broadcast,6) || !bytes_equal(f+6,scan.station,6) || f[12]!=8 || f[13] ||
       f[14]!=0x45 || f[23]!=17 || !bytes_equal(f+34,ports,4) ||
       !bytes_equal(f+30,broadcast,4) || f[42]!=1 || !bytes_equal(f+70,scan.station,6) ||
       f[282]!=53 || f[283]!=1 || (f[284]!=1 && f[284]!=3))return false;
    bool qos=l->m4_kind==0x88;
    uint8_t h[26]={l->m4_kind,1};
    for(unsigned i=0;i<6;i++) {
        h[i+4]=live_join.peer.aa[i];h[i+10]=scan.station[i];h[i+16]=f[i];
        lease_plain[i]=lease_snap[i];
    }
    h[24]=l->m2_tid;
    for(unsigned i=12;i<n;i++)lease_plain[i-6]=f[i];
    a->tx_size=qos?wpa2_ccmp_seal_qos(&secret.ccmp,1,h,lease_plain,n-6,a->tx,sizeof a->tx):
        wpa2_ccmp_seal(&secret.ccmp,1,h,lease_plain,n-6,a->tx,sizeof a->tx);
    erase_private(lease_plain,sizeof lease_plain);
    return a->tx_size==(qos?26:24)+STA_LEASE_BODY;
}

static uint64_t lease_poll(void *ctx,uint64_t budget,bool verbose) {
    (void)verbose;
    struct sta_data *a=ctx;
    struct sta_proof *w=&secret.wire;
    struct sta_link *l=&link_result;
    if(!budget || !lease_current(ctx,1) || !a->pump())return 0;
    /* An offer can arrive with the TX status. Defer stack delivery until
     * its synchronous Request callback can reserve a fresh packet. */
    if(!w->protected_size || !lease_idle(ctx,1))return 0;
    const uint8_t *f=w->protected_frame;
    l->protected_checked++;
    unsigned n=wpa2_ccmp_open(&secret.ccmp,1,f,w->protected_size,lease_plain,sizeof lease_plain);
    w->protected_size=0;
    if(!n)return 0;
    l->protected_valid=true;
    lease.received++;
    bool dhcp=n>=36 && n<=NET_DEVICE_FRAME_MAX-6 && bytes_equal(lease_plain,lease_snap,8) &&
        lease_plain[8]==0x45 && lease_plain[17]==17 && !(lease_plain[14]&0x3f) && !lease_plain[15] &&
        !lease_plain[28] && lease_plain[29]==67 && !lease_plain[30] && lease_plain[31]==68;
    if(dhcp) {
        for(unsigned i=0;i<6;i++) {
            lease_frame[i]=f[i+4];
            lease_frame[i+6]=f[i+16];
        }
        for(unsigned i=6;i<n;i++)lease_frame[i+6]=lease_plain[i];
    }
    erase_private(lease_plain,sizeof lease_plain);
    if(!dhcp)return 0;
    lease.delivered++;
    net_handle_ethernet_frame(lease_frame,n+6);
    erase_private(lease_frame,sizeof lease_frame);
    return 1;
}

static void lease_network(struct sta_data *a) {
    struct net_device_ops provider={.name="bcm4360",.context=a,.priority=100,
        .send=lease_send,.poll=lease_poll,.link=lease_link};
    for(unsigned i=0;i<6;i++)provider.mac[i]=scan.station[i];
    const struct net_bounded_probe_io io={.context=a,.current=lease_current,.retry_ready=lease_idle};
    struct net_bounded_probe *p=&lease_probe;
    lease.registered=net_device_registry_empty() && net_device_register(&provider);
    if(!lease.registered)return;
    lease.admitted=net_bounded_probe_init_connection(p,&io,&provider,1,timer_monotonic_us()+2500000);
    if(lease.admitted) {
        int64_t ip=net_dhcp_request_bounded(p);
        struct srv_net_status_info info;
        const struct net_dhcp_observation *o=&p->dhcp_observation;
        lease.discover=o->discover_queued;lease.request=o->request_queued;
        lease.offer=o->accepted_offer;lease.ack=o->accepted_ack;
        lease.end=o->end_reason;lease.reject=o->last_reject;
        lease.configured=ip>0 && o->success && lease_idle(a,1) &&
            net_status_info(&info)==0 && info.dhcp_configured && info.local_ip==(uint32_t)ip;
        bool closed=ip>0?net_bounded_probe_disconnect(p):net_bounded_connection_abort_bootstrap(p);
        lease.cleared=closed && net_status_info(&info)==0 && !info.dhcp_configured &&
            !info.local_ip && !info.router_ip && !info.dns_ip;
    }
    lease.retired=net_device_retire(&provider);
    if(lease.retired)erase_private(p,sizeof *p);
}

static void lease_report(const struct sta_link *l) {
    console_printf("air-bcm4360: data_tx=%u released=%u queue=%u kind=%x length=%u check=%u polls=%u fault=%u\n",
        (uint64_t)l->data_tx,(uint64_t)l->data_released,(uint64_t)l->data_queue,(uint64_t)l->data_kind,
        (uint64_t)l->data_length,(uint64_t)l->data_check,(uint64_t)l->data_polls,(uint64_t)l->data_fault);
    console_printf("air-bcm4360: dhcp_registered=%u admitted=%u discover=%u offer=%u request=%u ack=%u configured=%u cleared=%u retired=%u\n",
        (uint64_t)lease.registered,(uint64_t)lease.admitted,(uint64_t)lease.discover,(uint64_t)lease.offer,
        (uint64_t)lease.request,(uint64_t)lease.ack,(uint64_t)lease.configured,(uint64_t)lease.cleared,(uint64_t)lease.retired);
    console_printf("air-bcm4360: dhcp_end=%u reject=%u decrypted=%u delivered=%u\n",
        (uint64_t)lease.end,(uint64_t)lease.reject,(uint64_t)lease.received,(uint64_t)lease.delivered);
}
