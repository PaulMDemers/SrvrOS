/* One early-boot network provider. The stack constructs and checks DHCP, ARP, DNS and TCP.
 * The provider owns all 802.11 framing and keeps keys and cleartext out of
 * the STA arena. Polling never recursively calls the guarded radio service. */
#include <srvros/net.h>
#include <srvros/net_device.h>
#include <srvros/process.h>
#include <srvros/scheduler.h>

static struct {
    bool requested,registered,admitted,configured,cleared,retired;
    unsigned discover,offer,request,ack,end,reject,received,delivered;
    uint64_t address_us;
    unsigned bootstrap_rx;
    bool address_reported;
    unsigned arp,queries,dns_end;
    bool resolved,gateway,answer,http_resolved;
    bool worker,stopped,client,expired,reset_sockets;
    unsigned fin,queued,frames_tx,frames_rx;
    volatile bool dispatch;
    uint64_t supervisor,service,turns,packets,polls,quiet_since;
    unsigned http_arp,syn,acks,get,reset,tcp_rx,http_status,http_end;
} lease;
_Static_assert(STA_HTTP_TX_MAX==1+NET_HTTP_SERIES_COUNT*12,"gateway ARP and capped TCP flows");
static struct {
#ifdef SRVROS_AIR71_ENDURANCE
    /* Even windows cover HTTP flows, odd windows the intervening pauses.
     * Only aggregates survive frame erasure. Reset with each association. */
#ifdef SRVROS_AIR71_GATEWAY
    uint64_t last_reply;
    unsigned replies,limited,rejected;
#endif
    unsigned window;
    struct route_counts {
        uint64_t sealed_syn,open_failed,short_snap,other;
        uint64_t arp,ask_local,router_ask,broadcast_ask,router_reply,changed;
        uint64_t tcp,accepted,synack,wrong_dst,wrong_hop,header,wrong_ip,stale,wrong_port;
    } path[2*NET_HTTP_SERIES_COUNT-1];
#endif
    unsigned completed,acks,received,turns,gap_polls,busy_ticks;
    bool drain_timeout,inject_loss,loss_verified;
    volatile bool carrier_down;
    unsigned loss_waits;
    uint64_t start,span,max_poll_gap;
} series;
/* Only retain these addresses while the production stack owns the link. */
static struct {
    uint32_t local,router,server,target,http_ip;
    uint16_t client,ports[NET_HTTP_SERIES_COUNT];
    uint8_t mac[6];
} route;
static struct net_bounded_probe lease_probe;
/* TCP may publish a GET immediately behind the SYN ACK, or a FIN
 * behind a receive ACK. Keep the second sealed packet off the DMA
 * queue until the first has been submitted. Never overwrite either. */
static struct sta_ciphertext deferred;
static uint8_t lease_frame[NET_DEVICE_FRAME_MAX],lease_plain[WPA2_CCMP_DATA_MAX];
static const uint8_t lease_snap[]={0xaa,0xaa,3,0,0,0,8,0};

static bool lease_current(void *ctx,uint64_t token) {
    const struct sta_link *l=&link_result;
    return ctx==&secret.wire.data && token==epoch && l->active && l->data_mode &&
        !l->data_fault && !l->repeat_m3 && !l->peer_exit && !l->blocked_stage;
}

static bool lease_idle(void *ctx,uint64_t token) {
    return lease_current(ctx,token) && !deferred.size && !secret.wire.data.tx_size &&
        link_result.data_tx==link_result.data_released &&
        link_result.rxba_mapped==link_result.rxba_released &&
        link_result.sync_mapped==link_result.sync_released;
}

static bool lease_link(void *ctx,struct net_device_link *link) {
    *link=(struct net_device_link){.up=lease_current(ctx,epoch) && !series.carrier_down};
    return true;
}

static uint32_t lease_ip(const uint8_t *f) {
    return (uint32_t)f[0]<<24 | (uint32_t)f[1]<<16 | (uint32_t)f[2]<<8 | f[3];
}

_Static_assert(NET_DEVICE_FRAME_MAX-6+16==STA_DATA_BODY_MAX,"Ethernet MTU");

#ifdef SRVROS_AIR71_ENDURANCE
/* Observe the existing verdict, never deliver additional traffic or
 * update the ARP cache. The caller has authenticated and unpacked SNAP. */
static void observe_route(struct route_counts *c,const uint8_t *e,unsigned size,bool delivered) {
    static const uint8_t broadcast[]={255,255,255,255,255,255};
    static const uint8_t arp[]={8,6,0,1,8,0,6,4,0};
    bool local=bytes_equal(e,scan.station,6);
    if(size>=42 && bytes_equal(e+12,arp,sizeof arp)) {
        ++c->arp;
        bool group=bytes_equal(e,broadcast,6);
        if((!local && !group) || lease_ip(e+38)!=route.local ||
           !bytes_equal(e+6,e+22,6) || (e[6]&1))return;
        if(e[21]==1)++c->ask_local;
        if(lease_ip(e+28)!=route.router || (e[21]!=1 && e[21]!=2))return;
        if(!bytes_equal(e+22,route.mac,6))++c->changed;
        else if(e[21]==1) {
            ++c->router_ask;
            if(group)++c->broadcast_ask;
        } else ++c->router_reply;
        return;
    }
    if(size<34 || e[12]!=8 || e[13] || e[23]!=6) { ++c->other;return; }
    ++c->tcp;
    if(delivered) {
        ++c->accepted;
        if(size>=54 && (e[47]&0x12)==0x12)++c->synack;
    } else if(!local)++c->wrong_dst;
    else if(!bytes_equal(e+6,route.mac,6))++c->wrong_hop;
    else if(size<54 || e[14]!=0x45 || (e[20]&0x3f) || e[21])++c->header;
    else if(lease_ip(e+26)!=route.http_ip || lease_ip(e+30)!=route.local)++c->wrong_ip;
    else if(!route.client || lease.reset)++c->stale;
    else ++c->wrong_port;
}

static void report_route(void) {
#ifdef SRVROS_AIR71_GATEWAY
    console_printf("air71-gateway: epoch=%u replies=%u limited=%u rejected=%u tx=%u released=%u\n",
        epoch,(uint64_t)series.replies,(uint64_t)series.limited,(uint64_t)series.rejected,
        (uint64_t)link_result.data_tx,(uint64_t)link_result.data_released);
#endif
    for(unsigned i=0;i<=series.window;i++) {
        const struct route_counts *c=&series.path[i];
        console_printf("air71-route: epoch=%u window=%u sealed_syn=%u open_failed=%u short_snap=%u other=%u arp=%u ask_local=%u router_ask=%u broadcast_ask=%u router_reply=%u changed=%u\n",
            epoch,(uint64_t)i,c->sealed_syn,c->open_failed,c->short_snap,c->other,c->arp,
            c->ask_local,c->router_ask,c->broadcast_ask,c->router_reply,c->changed);
        console_printf("air71-filter: epoch=%u window=%u tcp=%u accepted=%u synack=%u wrong_dst=%u wrong_hop=%u header=%u wrong_ip=%u stale=%u wrong_port=%u\n",
            epoch,(uint64_t)i,c->tcp,c->accepted,c->synack,c->wrong_dst,c->wrong_hop,
            c->header,c->wrong_ip,c->stale,c->wrong_port);
    }
}
#endif

/* After DHCP the desktop stack owns addressing, transport and payloads.
 * Keep the station boundary and the supported Ethernet types here. */
static bool lease_ethernet(const uint8_t *f,unsigned n,bool tx) {
    static const uint8_t broadcast[]={255,255,255,255,255,255};
    static const uint8_t arp[]={0,1,8,0,6,4,0};
    if(n<34 || n>NET_DEVICE_FRAME_MAX || (f[6]&1) || f[12]!=8)return false;
    if(!bytes_equal(f,broadcast,6) && ((f[0]&1) || (!tx && !bytes_equal(f,scan.station,6))))return false;
    if(f[13]==6)return n>=42 && bytes_equal(f+14,arp,sizeof arp) && (f[21]==1 || f[21]==2);
    unsigned ihl=4*(f[14]&15),length=f[16]*256+f[17];
    return !f[13] && f[14]>>4==4 && ihl>=20 && ihl<=length && length<=n-14;
}

/* Observe socket lifetimes without gating traffic on TCP flags or ports. */
static void lease_sent(const uint8_t *f) {
    lease.frames_tx++;
    unsigned ihl=4*(f[14]&15);
    if(f[13] || f[23]!=6 || (f[20]&0x3f) || f[21] || (unsigned)(f[16]*256+f[17])<ihl+20)return;
    unsigned flags=f[14+ihl+13];
    if(flags&2)lease.syn++;
    if(flags&1)lease.fin++;
}

static bool lease_destination(uint32_t ip) {
    unsigned first=ip>>24,second=(ip>>16)&255;
    if(!first || first==10 || first==127 || first>=224 || (first==169 && second==254) ||
       (first==100 && second>=64 && second<=127) || (first==172 && second>=16 && second<=31) ||
       (first==192 && second==168) || ip==route.local || ip==route.router)return false;
    return true;
}

/* Each TCP flow is the stack's fixed example.com GET via the router.
 * Bind the ephemeral port once. Do not follow redirects or accept payload
 * on any other segment. */
static bool lease_tcp(const uint8_t *f,unsigned n) {
    static const uint8_t request[]=NET_HTTP_PROBE_REQUEST;
    _Static_assert(sizeof request-1==STA_GET_BYTES,"STA frame budget");
    if(n<54 || !lease.http_resolved || !bytes_equal(f,route.mac,6) ||
       f[12]!=8 || f[13] || f[14]!=0x45 || f[23]!=6 || (f[20]&0x3f) || f[21] ||
       (unsigned)(f[16]*256+f[17])!=n-14 || lease_ip(f+26)!=route.local ||
       lease_ip(f+30)!=route.http_ip || f[36] || f[37]!=80 || lease.reset)return false;
    uint16_t port=f[34]*256+f[35];
    if(!route.client) {
        if(port<49152 || n!=58 || f[46]!=0x60 || f[47]!=2)return false;
        if(series.completed>=NET_HTTP_SERIES_COUNT)return false;
        for(unsigned i=0;i<series.completed;i++)if(route.ports[i]==port)return false;
        route.ports[series.completed]=route.client=port;
        lease.syn++;
    } else if(route.client!=port || f[46]!=0x50)return false;
    else if(n==54 && f[47]==16 && lease.acks<9)lease.acks++;
    else if(n==54 && f[47]==20 && lease.acks)lease.reset++;
    else if(n==54+STA_GET_BYTES && f[47]==24 && lease.acks && !lease.get &&
            bytes_equal(f+54,request,STA_GET_BYTES))lease.get++;
    else return false;
    return true;
}

/* Internal group acknowledgements never enter the IP transmit API. */
static bool lease_seal(struct sta_data *a,const uint8_t *f,uint16_t n,bool normal) {
    const struct sta_link *l=&link_result;
    bool qos=l->m4_kind==0x88;
    uint8_t h[26]={l->m4_kind,1};
    for(unsigned i=0;i<6;i++) {
        h[i+4]=live_join.peer.aa[i];h[i+10]=scan.station[i];h[i+16]=f[i];
        lease_plain[i]=lease_snap[i];
    }
    h[24]=l->m2_tid;
    for(unsigned i=12;i<n;i++)lease_plain[i-6]=f[i];
    bool queue=a->tx_size!=0;
    uint8_t *out=queue?deferred.frame:a->tx;
    unsigned size=qos?wpa2_ccmp_seal_qos(&secret.ccmp,epoch,h,lease_plain,n-6,out,sizeof a->tx):
        wpa2_ccmp_seal(&secret.ccmp,epoch,h,lease_plain,n-6,out,sizeof a->tx);
    erase_private(lease_plain,sizeof lease_plain);
    if(size!=(qos?26u:24u)+n-6+16)return false;
    if(queue) {
        deferred.size=size;
        ++lease.queued;
    } else {
        for(unsigned i=0;i<6;i++)a->destination[i]=f[i];
        a->tx_size=size;
    }
    if(normal)lease_sent(f);
    return true;
}

#ifdef SRVROS_AIR71_GATEWAY
enum { GATEWAY_REPLY_MAX=8 };
/* Accept only authenticated Ethernet/IPv4 requests for this station.
 * An ARP probe can have an empty target hardware address. Never echo
 * request padding, learn a new binding, or offer a general ARP sender. */
static bool gateway_request(const uint8_t *e,unsigned n) {
    static const uint8_t broadcast[]={255,255,255,255,255,255},zero[6]={0};
    static const uint8_t request[]={8,6,0,1,8,0,6,4,0,1};
    return n>=42 && n<=60 && bytes_equal(e+12,request,sizeof request) &&
        (bytes_equal(e,scan.station,6) || bytes_equal(e,broadcast,6)) &&
        !(route.mac[0]&1) && !bytes_equal(route.mac,zero,6) &&
        !bytes_equal(route.mac,scan.station,6) && bytes_equal(e+6,route.mac,6) &&
        bytes_equal(e+22,route.mac,6) && lease_ip(e+28)==route.router &&
        (bytes_equal(e+32,zero,6) || bytes_equal(e+32,scan.station,6)) &&
        route.router && route.local && route.router!=route.local && lease_ip(e+38)==route.local;
}

static void gateway_reply(struct sta_data *a,const uint8_t *e,unsigned n) {
    if(n<42 || e[12]!=8 || e[13]!=6 || e[20] || e[21]!=1)return;
    if(!gateway_request(e,n) || !lease.worker || !lease.dispatch || lease.stopped ||
       !lease.service || scheduler_current_thread_id()!=lease.service || lease.service==lease.supervisor ||
       !lease.configured || lease.expired || lease.cleared || series.inject_loss || series.carrier_down ||
       !lease.http_resolved || route.target!=route.router || !lease_idle(a,epoch) ||
       !net_gateway_lease_current(&lease_probe,epoch,route.local,route.router,route.mac)) {
        ++series.rejected;
        return;
    }
    uint64_t now=timer_monotonic_us();
    if(series.replies>=GATEWAY_REPLY_MAX || link_result.data_tx>=44 ||
       (series.replies && (now<series.last_reply || now-series.last_reply<1000000))) {
        ++series.limited;
        return;
    }
    uint8_t reply[42]={[12]=8,6,0,1,8,0,6,4,0,2};
    for(unsigned i=0;i<6;i++) {
        reply[i]=reply[32+i]=route.mac[i];
        reply[6+i]=reply[22+i]=scan.station[i];
    }
    for(unsigned i=0;i<4;i++) {
        reply[28+i]=(uint8_t)(route.local>>(24-8*i));
        reply[38+i]=(uint8_t)(route.router>>(24-8*i));
    }
    bool ok=lease_seal(a,reply,sizeof reply,false);
    erase_private(reply,sizeof reply);
    if(!ok) {link_result.data_fault=true;return;}
    series.last_reply=now;
    ++series.replies;
}
#endif

static bool lease_send(void *ctx,const uint8_t *f,uint16_t n) {
    static const uint8_t broadcast[]={255,255,255,255,255,255};
    static const uint8_t ports[]={0,68,0,67};
    static const uint8_t arp[]={8,6,0,1,8,0,6,4,0,1};
    static const uint8_t question[]={7,'e','x','a','m','p','l','e',3,'c','o','m',0,0,1,0,1};
    struct sta_data *a=ctx;
    const struct sta_link *l=&link_result;
    bool normal=client_mode && lease.configured && lease.worker && !lease.stopped;
    if(series.carrier_down || !lease_current(ctx,epoch) || (!normal && !lease_idle(ctx,epoch)) || deferred.size ||
       l->data_tx+!!a->tx_size>=sta_lifetime_limit(personal.enabled,STA_LEASE_TX_MAX) || !f || n<(normal?34:42) || (client_mode && lease.configured && !normal) ||
       !bytes_equal(f+6,scan.station,6))return false;
    /* Three DHCP packets, two ARPs, three queries and one or three TCP flows
     * with at most nine ACKs. Keep the original DHCP-only limit. */
    if(air71_dhcp && (lease.configured?(!air71_http || l->data_tx>=(air71_worker?44u:20u)):l->data_tx>=3))return false;
    if(!lease.configured) {
        if(n!=STA_LEASE_PLAIN+6 || !bytes_equal(f,broadcast,6) || f[12]!=8 || f[13] ||
           f[14]!=0x45 || f[23]!=17 || !bytes_equal(f+34,ports,4) ||
           !bytes_equal(f+30,broadcast,4) || f[42]!=1 || !bytes_equal(f+70,scan.station,6) ||
           f[282]!=53 || f[283]!=1 || (f[284]!=1 && f[284]!=3))return false;
    } else if(normal) {
        if(!lease_ethernet(f,n,true))return false;
    } else if(n==42) {
        uint32_t target=lease_ip(f+38);
        if(route.target || !target || (target!=route.router && target!=route.server) ||
           !bytes_equal(f,broadcast,6) || !bytes_equal(f+12,arp,sizeof arp) ||
           !bytes_equal(f+22,scan.station,6) || lease_ip(f+28)!=route.local)return false;
        if(route.http_ip) {
            if(target!=route.router)return false;
            lease.http_arp++;
        } else {
            lease.gateway=target==route.router;
            lease.arp++;
        }
        route.target=target;
    } else if(route.http_ip) {
        if(!lease_tcp(f,n))return false;
    } else {
        if(n!=71 || !lease.resolved || lease.queries>=3 || !bytes_equal(f,route.mac,6) ||
           f[12]!=8 || f[13] || f[14]!=0x45 || f[23]!=17 || lease_ip(f+26)!=route.local ||
           lease_ip(f+30)!=route.server || lease_ip(f+34)!=(53000u<<16 | 53u) ||
           !bytes_equal(f+54,question,sizeof question))return false;
        lease.queries++;
    }
    bool queued=lease_seal(a,f,n,normal);
#ifdef SRVROS_AIR71_ENDURANCE
    if(queued && lease.worker && n==58 && f[47]==2)++series.path[series.window].sealed_syn;
#endif
    if(queued && normal) {
        lease.quiet_since=0;
        if(!lease.dispatch)net_request_poll();
    }
    return queued;
}

/* A synchronous TCP poll may enqueue an ACK. Drain the single TX
 * slot before returning to the stack, without reentering RX delivery. */
static bool air71_drain_tcp(struct sta_data *a) {
    uint64_t start=timer_monotonic_us();
    for(unsigned i=0;i<2500;i++) {
        if(lease_idle(a,epoch))return true;
        uint64_t now=timer_monotonic_us();
        if(!lease_current(a,epoch) || now-start>=250000 || now>=lease_probe.deadline_us ||
           !a->pump())break;
    }
    link_result.data_fault=true;
    return false;
}

static uint64_t lease_receive(void *ctx,uint64_t budget,bool verbose) {
    (void)verbose;
    struct sta_data *a=ctx;
    struct sta_link *l=&link_result;
    if(!budget || !lease_current(ctx,epoch) || !a->pump())return 0;
    if(!a->tx_size && deferred.size) {
        for(unsigned i=0;i<deferred.size;i++)a->tx[i]=deferred.frame[i];
        for(unsigned i=0;i<6;i++)a->destination[i]=a->tx[16+i];
        a->tx_size=deferred.size;
        erase_private(&deferred,sizeof deferred);
    }
    /* An offer can arrive with the TX status. Defer stack delivery until
     * its synchronous Request callback can reserve a fresh packet. */
    if(!l->data_pending || !lease_idle(ctx,epoch))return 0;
    struct sta_ciphertext *c=&a->rx[a->head];
    const uint8_t *f=c->frame;
    a->head=(a->head+1)%STA_DATA_RX;
    l->data_pending--;
    l->protected_checked++;
    unsigned n=wpa2_ccmp_open(&secret.ccmp,epoch,f,c->size,lease_plain,sizeof lease_plain);
#ifdef SRVROS_AIR71_ENDURANCE
    if(lease.worker && !n)++series.path[series.window].open_failed;
#endif
    if(!n)return 0;
    l->protected_valid=true;
    if(personal.enabled)l->last_peer_us=timer_monotonic_us();
    lease.received++;
    static const uint8_t eapol[]={0xaa,0xaa,3,0,0,0,0x88,0x8e};
    if(personal.enabled && !personal.automatic && lease.configured && lease.worker &&
       !lease.expired && n>=8+99 && bytes_equal(lease_plain,eapol,8) &&
       bytes_equal(f+4,scan.station,6) && bytes_equal(f+16,live_join.peer.aa,6)) {
        const uint8_t *key=lease_plain+8;
        if(wpa2_ccmp_rotate(&secret.ccmp,epoch,key,n-8,lease_frame+14)) {
            for(unsigned i=0;i<6;i++) {
                lease_frame[i]=live_join.peer.aa[i];lease_frame[i+6]=scan.station[i];
            }
            lease_frame[12]=0x88;lease_frame[13]=0x8e;
            if(!lease_seal(a,lease_frame,14+99,true))lease.expired=true;
            else ++profiles.group_replies;
        } else if(key[0]==secret.ccmp.rotation.version && wpa2_hs_m1_valid(key,n-8)) {
            /* A protected fresh pairwise request requires a new association. */
            uint64_t replay=0;
            for(unsigned i=0;i<8;i++)replay=(replay<<8)|key[9+i];
            if(replay>secret.ccmp.rotation.replay) {
                ++profiles.pairwise_requests;
                lease.expired=true;
            }
        }
        erase_private(lease_frame,sizeof lease_frame);
        erase_private(lease_plain,sizeof lease_plain);
        return 0;
    }
    bool deliver=false;
    if(n>=(client_mode && lease.configured?28u:36u) && n<=NET_DEVICE_FRAME_MAX-6 && bytes_equal(lease_plain,lease_snap,6)) {
        for(unsigned i=0;i<6;i++) {
            lease_frame[i]=f[i+4];
            lease_frame[i+6]=f[i+16];
        }
        for(unsigned i=6;i<n;i++)lease_frame[i+6]=lease_plain[i];
        const uint8_t *e=lease_frame;
        bool local=bytes_equal(e,scan.station,6);
        bool udp=e[12]==8 && !e[13] && e[14]==0x45 && e[23]==17 && !(e[20]&0x3f) && !e[21];
        if(!lease.configured)deliver=udp && lease_ip(e+34)==(67u<<16 | 68u);
        else if(client_mode)deliver=lease_ethernet(e,n+6,false);
        else if(local && route.target && !((route.http_ip || lease.http_arp)?lease.http_resolved:lease.resolved)) {
            static const uint8_t reply[]={8,6,0,1,8,0,6,4,0,2};
            deliver=bytes_equal(e+12,reply,sizeof reply) && bytes_equal(e+6,e+22,6) &&
                lease_ip(e+28)==route.target && bytes_equal(e+32,scan.station,6) &&
                lease_ip(e+38)==route.local;
            if(deliver) {
                for(unsigned i=0;i<6;i++)route.mac[i]=e[6+i];
                if(route.http_ip || lease.http_arp)lease.http_resolved=true;
                else lease.resolved=true;
            }
        } else if(local && route.http_ip) {
            deliver=n>=48 && route.client && !lease.reset && bytes_equal(e+6,route.mac,6) &&
                e[12]==8 && !e[13] && e[14]==0x45 && e[23]==6 && !(e[20]&0x3f) && !e[21] &&
                lease_ip(e+26)==route.http_ip && lease_ip(e+30)==route.local &&
                lease_ip(e+34)==(80u<<16 | route.client);
            if(deliver)lease.tcp_rx++;
        } else if(local && lease.queries) {
            deliver=udp && bytes_equal(e+6,route.mac,6) && lease_ip(e+26)==route.server &&
                lease_ip(e+30)==route.local && lease_ip(e+34)==(53u<<16 | 53000u);
        }
#ifdef SRVROS_AIR71_ENDURANCE
        if(lease.worker)observe_route(&series.path[series.window],e,n+6,deliver);
#ifdef SRVROS_AIR71_GATEWAY
        if(!deliver && lease.worker)gateway_reply(a,e,n+6);
#endif
    } else if(lease.worker) {
        ++series.path[series.window].short_snap;
#endif
    }
    erase_private(lease_plain,sizeof lease_plain);
    if(!deliver) { erase_private(lease_frame,sizeof lease_frame);return 0; }
    if(client_mode && lease.configured)lease.frames_rx++;
    lease.delivered++;
    net_handle_ethernet_frame(lease_frame,n+6);
    erase_private(lease_frame,sizeof lease_frame);
    if(air71_http && !air71_worker && route.client && !air71_drain_tcp(a))return 0;
    return 1;
}

/* IRQ0 still runs during guarded vendor calls. Never let the timer's
 * TCP maintenance reenter this provider while the worker owns it. */
static bool lease_serviceable(void) {
    return lease.worker && !lease.stopped && !lease.dispatch && !series.carrier_down &&
        lease_current(&secret.wire.data,epoch);
}

static uint64_t lease_poll(void *ctx,uint64_t budget,bool verbose) {
    if(!lease.worker)return lease_receive(ctx,budget,verbose);
    /* Synchronous resolver and socket waits can ask for a poll. Only
     * the network worker may cross into STA after the handoff. */
    if(!lease_serviceable() || (client_mode && process_current()))return 0;
    uint64_t id=scheduler_current_thread_id();
    bool owner=air71_worker?(id && lease.supervisor && id!=lease.supervisor && !process_current() &&
        (!rejoin.first || rejoin.worker==id)):air_bcm4360_packet_owner(lease.supervisor,id);
    if(!owner || (lease.service && id!=lease.service)) {
        link_result.data_fault=true;
        return 0;
    }
    lease.service=id;
    lease.dispatch=true;
    if(personal.enabled && !personal.automatic && !lease.expired &&
       !net_dhcp_lease_service(&lease_probe,lease_idle(ctx,epoch))) {
        ++profiles.lease_losses;
        lease.expired=true;
    }
    /* Continue the device pump until any in-flight TX completion retires.
     * The stack refuses packets once the address expires. */
    unsigned checked=link_result.protected_checked;
    uint64_t received=lease_receive(ctx,budget,verbose);
    lease.polls++;
    if(received || checked!=link_result.protected_checked || link_result.data_pending ||
       !lease_idle(ctx,epoch))lease.quiet_since=0;
    else if(!lease.quiet_since)lease.quiet_since=timer_monotonic_us();
    /* One local carrier event from the worker, after the last TCP
     * exchange. Keep STA alive for the guarded physical disconnect. */
    if(air71_worker && epoch==1 && series.inject_loss && !received &&
       !link_result.data_pending && !link_result.rxba_pending && lease_idle(ctx,epoch))
        series.carrier_down=true;
    lease.dispatch=false;
    return received;
}

/* Count only complete exchanges. The CCMP counters and worker remain
 * live across TCP slots. Do not carry over the old port or ACK budget. */
static bool lease_complete(unsigned completed,int64_t status) {
    lease.http_end=lease_probe.http_observation.end_reason;
    lease.http_status=status>0?(unsigned)status:0;
    if(completed!=series.completed+1 || completed>NET_HTTP_SERIES_COUNT ||
       status<200 || status>=400 || lease.http_end!=NET_HTTP_ANSWER ||
       lease.syn!=1 || lease.get!=1 || lease.reset!=1 || lease.acks<2 ||
       lease.acks>lease.tcp_rx || !lease_idle(&secret.wire.data,epoch))return false;
    series.completed=completed;
    series.acks+=lease.acks;
    series.received+=lease.tcp_rx;
    series.span=timer_monotonic_us()-series.start;
    return true;
}

static bool series_interrupted(void *unused) {
    (void)unused;
    return !lease_serviceable();
}

static bool series_expired(uint64_t now,uint64_t deadline) {
    return now>=deadline && (!air71_endurance || now-deadline>=56000000ull);
}

static bool lease_between(unsigned completed,int64_t status) {
    if(!lease_complete(completed,status))return false;
#ifdef SRVROS_AIR71_ENDURANCE
    if(completed>=NET_HTTP_SERIES_COUNT)return false;
    series.window=2*completed-1;
#endif
    if(!air71_worker) {
        if(completed==1)home_connected();
        if(!home.connected)return false;
    }
    uint64_t start=timer_monotonic_us(),before=lease.polls,busy_since=0,now=start;
    uint64_t last_poll=start,observed=before;
    bool pending=false;
    do {
        if(++series.turns>(air71_endurance?6500u:500u))return false;
        if(air71_worker) {
            static struct scheduler_wait_queue gap;
            if(!lease_serviceable() ||
               !scheduler_wait_timeout(&gap,series_interrupted,NULL,timer_ticks()+1))return false;
            if(!lease_serviceable())return false;
            now=timer_monotonic_us();
            if(now<start || series_expired(now,lease_probe.deadline_us))return false;
            if(air71_endurance) {
                uint64_t gap=now-last_poll;
                if(gap>series.max_poll_gap)series.max_poll_gap=gap;
                if(gap>=250000 || lease.polls<observed)return false;
                if(lease.polls>observed) {
                    last_poll=now;
                    observed=lease.polls;
                }
            }
            /* The AP can negotiate block ACK while TCP is quiet. Only
             * the worker may retire that reply and drain buffered RX.
             * Never extend the probe or start a flow on a busy queue. */
            if(pending && now-busy_since>=250000) {
                series.drain_timeout=true;
                return false;
            }
            bool busy=!lease_idle(&secret.wire.data,epoch) || link_result.data_pending;
            if(busy) {
                if(!pending)busy_since=now;
                ++series.busy_ticks;
            }
            pending=busy;
        } else {
            if(!air_bcm4360_home_turn() || !lease_serviceable() ||
               !lease_idle(&secret.wire.data,epoch) ||
               wifi_service_take(home.owner,&home,&home.command))return false;
            now=timer_monotonic_us();
        }
    } while(pending || now-start<(air71_endurance?30000000u:air71_worker?2000000u:1250000u));
    if(air71_worker) {
        if(lease.polls<=before)return false;
        series.gap_polls+=lease.polls-before;
    }
#ifdef SRVROS_AIR71_ENDURANCE
    series.window=2*completed;
#endif
    route.client=0;
    lease.syn=lease.acks=lease.get=lease.reset=lease.tcp_rx=0;
    return true;
}

/* Check the selected provider on both sides of the asynchronous loss.
 * The normal stop path is still required on the replacement connection.
 * A missed event, stalled pump or adapter error cannot authorize reuse. */
static bool worker_loss_observed(struct net_bounded_probe *p) {
    static struct scheduler_wait_queue loss_wait;
    struct srv_net_status_info info={0};
    uint64_t start=timer_monotonic_us(),before=lease.polls;
    if(!lease_serviceable() || !lease_idle(&secret.wire.data,epoch) ||
       net_status_info(&info) || !info.worker_started || info.tcp_connection_count ||
       !info.dhcp_configured || !(info.link_flags&SRV_NET_LINK_KNOWN) ||
       !(info.link_flags&SRV_NET_LINK_UP) || series_expired(start,p->deadline_us))return false;
    series.inject_loss=true;
    do {
        if(++series.loss_waits>25 ||
           !scheduler_wait_timeout(&loss_wait,series_interrupted,NULL,timer_ticks()+1))return false;
        uint64_t now=timer_monotonic_us();
        if(now-start>=250000 || series_expired(now,p->deadline_us) || !lease_current(&secret.wire.data,epoch))return false;
    } while(!series.carrier_down);
    return lease.polls>before && !lease.dispatch && !link_result.data_pending &&
        !link_result.rxba_pending && lease_idle(&secret.wire.data,epoch) &&
        !net_status_info(&info) && info.worker_started && !info.tcp_connection_count &&
        (info.link_flags&SRV_NET_LINK_KNOWN) && !(info.link_flags&SRV_NET_LINK_UP);
}

/* Reject local, private, shared, link-local and multicast destinations.
 * A separate LAN resolver may have populated only its own ARP entry. */
static void lease_http(const struct net_bounded_probe_io *io,struct net_bounded_probe *p,uint32_t ip) {
    if(!lease_destination(ip))return;
    route.http_ip=ip;
    lease.http_resolved=lease.gateway;
    if(!lease.gateway) {
        route.target=0;
        erase_private(route.mac,sizeof route.mac);
    }
    if(air71_http && !air71_worker) {
        if(net_prepare_route_bounded(p,ip)!=0 || !lease.http_resolved || !lease_idle(io->context,epoch))return;
        series.start=timer_monotonic_us();
        int64_t status=net_http_status_bounded(p,ip);
        if(air71_drain_tcp(io->context))lease_complete(1,status);
        else {
            /* The final RST is submitted after the last stack poll.
             * Mark transport loss before close so the stack discards
             * the lease without invoking the failed adapter again. */
            p->failed=true;
            p->protocol_failed=false;
            lease.http_end=NET_HTTP_GUARD_FAILED;
        }
        return;
    }
    lease.supervisor=scheduler_current_thread_id();
    if(!lease.supervisor || net_prepare_route_bounded(p,ip)!=0 ||
       !lease.http_resolved || !lease_idle(io->context,epoch))return;
    /* CPU0 remains IRQ-masked across publication and stop. Between
     * them the supervisor sleeps and the network worker services STA. */
    lease.worker=net_bounded_connection_start_worker(p,lease_serviceable);
    if(!lease.worker)return;
    series.start=timer_monotonic_us();
    int64_t status=net_http_series_worker(p,ip,io,lease_between);
    bool complete=lease_complete(series.completed+1,status) && series.completed==NET_HTTP_SERIES_COUNT;
    if(complete && !air71_worker)home.disconnect=home_request(SRV_WIFI_DISCONNECT,4000000);
    if(complete && air71_worker && epoch==1)series.loss_verified=worker_loss_observed(p);
    lease.stopped=series.carrier_down?net_bounded_connection_lost(p):net_bounded_connection_stop_worker(p);
    if(!lease.stopped || !lease_idle(io->context,epoch))link_result.data_fault=true;
}

/* After DHCP, only the worker and the desktop own traffic. The radio
 * controller waits for a public Disconnect command, independently of
 * which applications run. The one-shot image retains a fault deadline. */
static bool profile_link_missing(uint64_t now) {
    const struct sta_link *l=&link_result;
    /* Some STA configurations filter all beacons. Arm the silence
     * detector only after seeing periodic traffic from the pinned BSS.
     * An idle TCP connection alone is never evidence of radio loss. */
    return personal.enabled && !personal.automatic &&
        (l->link_departed || (l->peer_beacons>=3 && now>l->last_peer_us &&
                             now-l->last_peer_us>=8000000));
}

/* The worker still pumps STA even in an otherwise silent BSS. Never
 * postpone a queued completion, rekey, packet backlog or departure. */
static bool lease_quiet(void) {
    if(!air_bcm4360_adaptive() || !personal.enabled || personal.automatic ||
       !lease.quiet_since || !lease_serviceable() || lease.expired ||
       link_result.data_pending || link_result.rxba_pending || link_result.link_departed ||
       !lease_idle(&secret.wire.data,epoch))return false;
    uint64_t now=timer_monotonic_us();
    return now>=lease.quiet_since && now-lease.quiet_since>=500000 && !profile_link_missing(now);
}

static void lease_client(struct net_bounded_probe *p) {
    lease.supervisor=scheduler_current_thread_id();
    lease.worker=lease.supervisor && net_bounded_connection_start_adaptive(p,lease_serviceable,lease_quiet);
    if(!lease.worker)return;
    home_connected();
    uint64_t health_at=0;
    bool sleep_menu=sleep_link.park && epoch<=sleep_link.limit && sleep_link.restored+1==epoch &&
        sleep_link.requested==sleep_link.restored && profiles.autojoin==epoch &&
        !profiles.paused && !profiles.losses && !home.rejections && !session_only &&
        personal.enabled && !personal.automatic && connection_clock.connected;
    if(sleep_menu)__atomic_store_n(&sleep_link.awaiting,epoch,__ATOMIC_RELEASE);
    bool offered=false;
    uint64_t deadline=timer_monotonic_us()+125000000;
    while(home.connected && lease_serviceable() &&
          (air_bcm4360_interactive() || timer_monotonic_us()<deadline)) {
        if(wifi_service_take(home.owner,&home,&home.command)) {
            home.disconnect=home.command.operation==SRV_WIFI_DISCONNECT;
            break;
        }
        uint64_t now=timer_monotonic_us();
        if(personal.enabled && !personal.automatic && now>=health_at) {
            uint64_t last=link_result.last_peer_us;
            unsigned state=last && now>=last && now-last<3000000?SRV_WIFI_LINK_RECENT:
                link_result.peer_beacons>=3?SRV_WIFI_LINK_QUIET:0;
            wifi_service_link(home.owner,&home,epoch+home.rejections,state);
            health_at=now+500000;
        }
#ifdef SRVROS_PRO112_WIFI
        if (lid_requested112() && lease_idle(&secret.wire.data,epoch)) {
            struct srv_wifi_select r={.version=SRV_WIFI_VERSION,.size=sizeof r,
                .owner=home.owner,.generation=epoch+home.rejections,.index=SRV_WIFI_NONE};
            if (wifi_service_request(SRV_WIFI_DISCONNECT,&r)==SRV_WIFI_OK &&
                wifi_service_take(home.owner,&home,&home.command)) {
                home.disconnect=home.command.operation==SRV_WIFI_DISCONNECT;
                if (home.disconnect && personal.index<personal.count &&
                    (profiles.saved&(1u<<personal.index))) {
                    r.generation++;
                    r.index=personal.index;
                    resume112=r;
                }
                break;
            }
        }
#endif
        if((lease.expired || profile_link_missing(now)) && lease_idle(&secret.wire.data,epoch)) {
            const struct srv_wifi_select r={.version=SRV_WIFI_VERSION,.size=sizeof r,
                .owner=home.owner,.generation=epoch+home.rejections,.index=SRV_WIFI_NONE};
            if(!wifi_service_request(SRV_WIFI_DISCONNECT,&r) &&
               wifi_service_take(home.owner,&home,&home.command)) {
                home.disconnect=home.command.operation==SRV_WIFI_DISCONNECT;
                profiles.lost=home.disconnect;
                ++profiles.losses;
                break;
            }
        }
        /* Give Settings and a real link loss priority. Request normal
         * teardown only for consecutive automatic saved connections. */
        if(sleep_menu && !offered && __atomic_load_n(&sleep_link.confirmed,__ATOMIC_ACQUIRE)==epoch) {
            __atomic_store_n(&sleep_link.menu,SLEEP_READY,__ATOMIC_RELEASE);
            offered=true;
        }
        if(sleep_menu && __atomic_load_n(&sleep_link.menu,__ATOMIC_ACQUIRE)==SLEEP_QUEUED &&
           !lease.expired && !profile_link_missing(now) && lease_idle(&secret.wire.data,epoch) &&
           !air_bcm4360_home_exited()) {
            const struct srv_wifi_select r={.version=SRV_WIFI_VERSION,.size=sizeof r,
                .owner=home.owner,.generation=epoch,.index=SRV_WIFI_NONE};
            if(wifi_service_request(SRV_WIFI_DISCONNECT,&r)==SRV_WIFI_OK) {
                if(!wifi_service_take(home.owner,&home,&home.command) ||
                   home.command.operation!=SRV_WIFI_DISCONNECT || home.command.serial!=2*epoch)break;
                home.disconnect=true;
                sleep_link.requested=epoch;
                console_printf("air72-sleep-request: source=menu epoch=%u\n",epoch);
                console_printf("air72-wifi-sleep: epoch=%u connected=1 auto=1\n",epoch);
                break;
            }
        }
        if(!air_bcm4360_connected_turn(epoch,lease.polls,lease.delivered,link_result.peer_beacons)) {
            home.disconnect=lease_serviceable() && home_exit_disconnect();
            break;
        }
    }
    if(sleep_menu) {
        __atomic_store_n(&sleep_link.menu,SLEEP_OFF,__ATOMIC_RELEASE);
        __atomic_store_n(&sleep_link.awaiting,0,__ATOMIC_RELEASE);
    }
    lease.client=home.disconnect;
    lease.stopped=net_bounded_connection_stop_worker(p);
    if(!lease.stopped) {
        lease.stopped=net_bounded_connection_lost(p);
        /* The network stack pins failed socket identities until close.
         * They cannot be reused for a new association. */
        lease.reset_sockets=lease.stopped && personal.enabled && !personal.automatic && home.disconnect;
        if(!lease.reset_sockets)link_result.data_fault=true;
    }
    if(!lease_idle(&secret.wire.data,epoch))link_result.data_fault=true;
    erase_private(&deferred,sizeof deferred);
}

static bool lease_transfer_valid(const struct sta_link *l) {
    unsigned base=lease.discover+lease.request+lease.arp+lease.queries+lease.http_arp;
#ifdef SRVROS_AIR71_GATEWAY
    if(series.replies>GATEWAY_REPLY_MAX)return false;
    base+=series.replies;
#endif
    if(air71_http && !air71_worker) {
        return lease.arp==1 && lease.resolved && lease.queries && lease.queries<=3 &&
            lease.answer && lease.dns_end==NET_DNS_ANSWER && lease.http_arp==!lease.gateway &&
            lease.http_resolved && lease.http_end==NET_HTTP_ANSWER && series.completed==1 &&
            lease.http_status>=200 && lease.http_status<400 && lease.syn==1 && lease.get==1 &&
            lease.reset==1 && lease.acks>=2 && lease.acks<=9 && lease.acks<=lease.tcp_rx &&
            l->data_tx==base+3+lease.acks && l->data_tx<=20;
    }
    if(client_mode) {
        return lease.client && l->data_tx==lease.discover+lease.request+lease.frames_tx &&
            lease.packets==lease.frames_rx && lease.delivered==lease.packets+lease.bootstrap_rx && lease.bootstrap_rx>=2;
    }
    return lease.arp==1 && lease.resolved && lease.queries && lease.http_resolved &&
        lease.http_arp==!lease.gateway && lease.syn==1 && lease.acks>=2 && lease.get==1 &&
        lease.tcp_rx>=2 && l->data_tx==base+3*series.completed+series.acks &&
        series.completed==NET_HTTP_SERIES_COUNT && series.turns>=2 && series.span>=(air71_endurance?60000000u:air71_worker?4000000u:2500000u) &&
        (!air71_worker || (epoch==1 ? series.loss_verified && series.carrier_down :
            epoch==2 && !series.inject_loss && !series.carrier_down)) &&
        lease.answer && lease.dns_end==NET_DNS_ANSWER && lease.reset==1 && lease.packets==series.received &&
        lease.http_end==NET_HTTP_ANSWER && lease.http_status>=200 && lease.http_status<400;
}

/* Park the selected adapter between leases. The registry is sealed at
 * bootstrap. The callback identity and station must remain unchanged. */
static bool provider_live;

static bool retire_provider(void) {
    if(!provider_live)return false;
    const struct net_device_ops id={.context=&secret.wire.data,.send=lease_send};
    if(!net_device_retire(&id))return false;
    provider_live=false;
    return true;
}

static void lease_network(struct sta_data *a) {
    struct net_device_ops provider={.name="bcm4360",.context=a,.priority=100,
        .send=lease_send,.poll=(air71_dhcp && !air71_worker)?lease_receive:lease_poll,.link=lease_link};
    for(unsigned i=0;i<6;i++)provider.mac[i]=scan.station[i];
    const struct net_bounded_probe_io io={.context=a,.current=lease_current,.retry_ready=lease_idle};
    struct net_bounded_probe *p=&lease_probe;
    if(epoch==1)provider_live=net_device_registry_empty() && net_device_register(&provider);
    lease.registered=provider_live && (epoch==1 || net_device_sole_selected_idle(&provider));
    if(!lease.registered)return;
    struct srv_net_status_info info={0};
    if(epoch>1 && (net_status_info(&info) || info.worker_started || info.local_ip ||
       info.dhcp_configured || info.tcp_connection_count))return;
    uint64_t polls=info.rx_worker_polls,packets=info.rx_worker_packets;
    lease.admitted=net_bounded_probe_init_connection(p,&io,&provider,epoch,timer_monotonic_us()+14000000);
    if(lease.admitted) {
        if(client_mode) {
            connection_clock.address_start=timer_monotonic_us();
            home_connect_gap(connection_clock.address_start);
        }
        int64_t ip=client_mode?net_dhcp_request_wireless(p):net_dhcp_request_bounded(p);
        const struct net_dhcp_observation *o=&p->dhcp_observation;
        lease.discover=o->discover_queued;lease.request=o->request_queued;
        lease.offer=o->accepted_offer;lease.ack=o->accepted_ack;
        lease.address_us=o->elapsed_us;
        lease.bootstrap_rx=lease.delivered;
        lease.end=o->end_reason;lease.reject=o->last_reject;
        lease.configured=ip>0 && o->success && lease_idle(a,epoch) &&
            net_status_info(&info)==0 && info.dhcp_configured && info.local_ip==(uint32_t)ip;
        if((!air71_dhcp || air71_http) && lease.configured && info.dns_ip && info.router_ip) {
            route.local=info.local_ip;route.router=info.router_ip;route.server=info.dns_ip;
            if(!air71_http && client_mode)lease_client(p);
            else {
                uint32_t answer=0;
                lease.answer=net_dns_resolve_bounded(p,"example.com",&answer)==0 && answer &&
                    p->arp_resolutions==1 && p->dns_queries==lease.queries && lease_idle(a,epoch);
                lease.dns_end=p->dns_observation.end_reason;
                if(lease.answer && lease.resolved)lease_http(&io,p,answer);
                erase_private(&answer,sizeof answer);
            }
            erase_private(&route,sizeof route);
        }
        bool closed=lease.worker?lease.stopped:
            p->failed && !p->protocol_failed?net_bounded_connection_discard_failed(p):
            p->failed?net_bounded_connection_abort_bootstrap(p):net_bounded_probe_disconnect(p);
        lease.cleared=closed && net_status_info(&info)==0 && !info.dhcp_configured &&
            !info.worker_started && (!info.tcp_connection_count || lease.reset_sockets) && !info.local_ip && !info.router_ip && !info.dns_ip;
        if(lease.worker && lease.cleared && info.rx_worker_polls>=polls && info.rx_worker_packets>=packets) {
            lease.turns=info.rx_worker_polls-polls;
            lease.packets=info.rx_worker_packets-packets;
        }
    }
    if(!rejoin.enabled || (air71_worker && epoch==2))lease.retired=retire_provider();
    if(lease.retired || lease.cleared)erase_private(p,sizeof *p);
}

/* Record aggregate bootstrap counts after the radio has stopped.
 * Do not print addresses, frame contents or transaction identifiers. */
static void lease_address_report(void) {
    if(!client_mode || !lease.admitted || lease.address_reported)return;
    lease.address_reported=true;
    const struct connection_clock *c=&connection_clock;
    if(rejoin.surveyed && c->connected) {
        console_printf("air-bcm4360: probe_epoch=%u polls=%u retry_us=%u\n",
            epoch,(uint64_t)probe_result.polls,c->retry_us);
        console_printf("air-bcm4360: work_epoch=%u setup_turns=%u setup_peak_us=%u up_us=%u link_turns=%u link_peak_us=%u probe_us=%u\n",
            epoch,c->setup_turns,c->setup_peak,radio_result.up_us,c->link_turns,c->link_peak,radio_result.probe_us);
        console_printf("air-bcm4360: connect_epoch=%u turns=%u attach_us=%u survey_us=%u peak_us=%u link_us=%u total_us=%u\n",
            epoch,c->turns,c->attach,c->survey_end-c->start-c->attach,c->peak,
            c->address_start-c->survey_end,c->connected-c->start+c->retry_us);
    }
    console_printf("air-bcm4360: address_epoch=%u discover=%u offer=%u request=%u ack=%u delivered=%u end=%u elapsed_us=%u\n",
        epoch,(uint64_t)lease.discover,(uint64_t)lease.offer,(uint64_t)lease.request,(uint64_t)lease.ack,
        (uint64_t)lease.bootstrap_rx,(uint64_t)lease.end,lease.address_us);
}

static void lease_report(const struct sta_link *l) {
    console_printf("air-bcm4360: data_chain=%u deferred=%u parked=%u\n",
        (uint64_t)l->sync_chained,(uint64_t)l->sync_deferred,(uint64_t)l->sync_parked);
    console_printf("air-bcm4360: data_sync=%u mapped=%u released=%u check=%u fifo=%u lag=%u kind=%x\n",
        (uint64_t)l->sync_sent,(uint64_t)l->sync_mapped,(uint64_t)l->sync_released,(uint64_t)l->sync_check,
        (uint64_t)l->sync_fifo,(uint64_t)l->sync_lag,(uint64_t)l->sync_kind);
    console_printf("air-bcm4360: rxba_seen=%u valid=%u candidate=%u mapped=%u check=%u sent=%u released=%u\n",
        (uint64_t)l->rxba_seen,(uint64_t)l->rxba_valid,(uint64_t)l->rxba_candidate,(uint64_t)l->rxba_mapped,
        (uint64_t)l->rxba_check,(uint64_t)l->rxba_sent,(uint64_t)l->rxba_released);
    console_printf("air-bcm4360: rxba_fifo=%u queues=%u tids=%u\n",
        (uint64_t)l->rxba_fifo,(uint64_t)l->rxba_queues,(uint64_t)l->rxba_tids);
    console_printf("air-bcm4360: rxba_tid=%u limit=%u window=%u status=%u proposal=%u\n",
        (uint64_t)l->rxba_tid,(uint64_t)l->rxba_limit,(uint64_t)l->rxba_window,(uint64_t)l->rxba_status,(uint64_t)l->rxba_type);
    console_printf("air-bcm4360: data_rx=%u peak=%u pending=%u drops=%u\n",
        (uint64_t)l->data_rx,(uint64_t)l->data_peak,(uint64_t)l->data_pending,(uint64_t)l->data_drops);
    console_printf("air-bcm4360: data_tx=%u released=%u queue=%u kind=%x length=%u check=%u polls=%u fault=%u\n",
        (uint64_t)l->data_tx,(uint64_t)l->data_released,(uint64_t)l->data_queue,(uint64_t)l->data_kind,
        (uint64_t)l->data_length,(uint64_t)l->data_check,(uint64_t)l->data_polls,(uint64_t)l->data_fault);
    console_printf("air-bcm4360: dhcp_registered=%u admitted=%u discover=%u offer=%u request=%u ack=%u configured=%u cleared=%u retired=%u\n",
        (uint64_t)lease.registered,(uint64_t)lease.admitted,(uint64_t)lease.discover,(uint64_t)lease.offer,
        (uint64_t)lease.request,(uint64_t)lease.ack,(uint64_t)lease.configured,(uint64_t)lease.cleared,(uint64_t)lease.retired);
    console_printf("air-bcm4360: dhcp_end=%u reject=%u decrypted=%u delivered=%u\n",
        (uint64_t)lease.end,(uint64_t)lease.reject,(uint64_t)lease.received,(uint64_t)lease.delivered);
    if(!client_mode)console_printf("air-bcm4360: route_arp=%u resolved=%u gateway=%u queries=%u answer=%u dns_end=%u\n",
        (uint64_t)lease.arp,(uint64_t)lease.resolved,(uint64_t)lease.gateway,
        (uint64_t)lease.queries,(uint64_t)lease.answer,(uint64_t)lease.dns_end);
    console_printf("air-bcm4360: net_worker=%u distinct=%u turns=%u packets=%u stopped=%u\n",
        (uint64_t)lease.worker,(uint64_t)(lease.service && lease.service!=lease.supervisor),
        lease.turns,lease.packets,(uint64_t)lease.stopped);
    if(client_mode) {
        console_printf("air-bcm4360: ethernet_tx=%u rx=%u syn=%u fin=%u queued=%u client=%u\n",
            (uint64_t)lease.frames_tx,(uint64_t)lease.frames_rx,(uint64_t)lease.syn,
            (uint64_t)lease.fin,(uint64_t)lease.queued,(uint64_t)lease.client);
        return;
    }
    if(air71_worker)console_printf("air71-worker: loss_armed=%u carrier_down=%u verified=%u waits=%u\n",
        (uint64_t)series.inject_loss,(uint64_t)series.carrier_down,(uint64_t)series.loss_verified,(uint64_t)series.loss_waits);
    if(air71_worker)console_printf("air71-worker: busy_ticks=%u drain_timeout=%u pending_rx=%u\n",
        (uint64_t)series.busy_ticks,(uint64_t)series.drain_timeout,(uint64_t)l->data_pending);
    console_printf("air-bcm4360: http_series=%u acks=%u tcp_rx=%u turns=%u span_us=%u\n",
        (uint64_t)series.completed,(uint64_t)series.acks,(uint64_t)series.received,
        (uint64_t)series.turns,series.span);
    console_printf("air-bcm4360: http_status=%u end=%u arp=%u resolved=%u syn=%u acks=%u get=%u reset=%u tcp_rx=%u\n",
        (uint64_t)lease.http_status,(uint64_t)lease.http_end,(uint64_t)lease.http_arp,(uint64_t)lease.http_resolved,
        (uint64_t)lease.syn,(uint64_t)lease.acks,(uint64_t)lease.get,(uint64_t)lease.reset,(uint64_t)lease.tcp_rx);
}
