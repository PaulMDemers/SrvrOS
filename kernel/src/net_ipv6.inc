/* One SLAAC prefix, default router and stable peer namespace per link. */
static const uint8_t ip6_loop[16]={ [15]=1 };
struct ip6_peer { uint8_t address[16],mac[6]; bool resolved; };
enum dad_state { DAD_READY, DAD_PENDING, DAD_WAIT, DAD_DUPLICATE };
struct dad_probe { enum dad_state state; uint64_t deadline; };
struct ip6_interface {
    const uint8_t *mac;
    uint8_t ip6_link[16];
    struct ip6_peer ip6_peers[128];
    unsigned ip6_count;
    struct {
        uint8_t address[16],router[16],mac[6],dns[16];
        uint64_t prefix_until,router_until,dns_until;
        bool on_link;
        uint8_t network[8];
        uint64_t network_until;
    } ip6_config;
    struct dad_probe link_probe,prefix_probe;
    uint64_t next_rs;
    unsigned rs_sent;
};
static struct ip6_interface interfaces[2];
bool net_ip6_mroute;
static const uint8_t all_nodes[16]={0xff,2,[15]=1};
static const uint8_t unspecified[16];

static struct ip6_interface *ip6_iface(uint32_t id) {
    return &interfaces[SRV_IP6_SECOND(id)];
}
static const uint8_t *iface_mac(struct ip6_interface *nic) {
    return nic==interfaces?local_mac:nic->mac;
}
static bool ip6_transmit(struct ip6_interface *nic,uint8_t *frame,uint16_t n) {
    if(nic==interfaces) return send_ethernet(frame,n);
    return net_device_secondary_send && net_device_secondary_send(frame,n);
}
static bool ip6_valid(uint64_t until) {
    return until && timer_monotonic_us()<until;
}
static bool ip6_assigned(struct ip6_interface *nic) {
    return nic->link_probe.state==DAD_READY && nic->prefix_probe.state==DAD_READY &&
        ip6_valid(nic->ip6_config.prefix_until);
}
static bool ip6_global(const uint8_t *a) {
    return (a[0]&0xe0)==0x20 || (a[0]&0xfe)==0xfc;
}
static bool ip6_multicast(const uint8_t *a) {
    unsigned scope=a[1]&15;
    return a[0]==255 && ((scope>=2 && scope<=5) || scope==8 || scope==14);
}
static bool ip6_wide(const uint8_t *a) {
    return ip6_global(a) || (ip6_multicast(a) && (a[1]&15)>2);
}
static bool ip6_scoped(const uint8_t *a) {
    if(a[0]!=0xfe || a[1]!=0x80) return false;
    for(unsigned i=2;i<8;i++) if(a[i]) return false;
    return true;
}
static const uint8_t *pd_router(const uint8_t *address);
static bool pd_lan(struct ip6_interface *nic);
static bool ip6_direct(struct ip6_interface *nic,const uint8_t *a) {
    if(!ip6_assigned(nic)) return false;
    if(pd_lan(nic)) return pd_router(a)!=NULL;
    if(auto6[nic!=interfaces]) {
        if(!ip6_valid(nic->ip6_config.network_until)) return false;
        for(unsigned i=0;i<8;i++) if(a[i]!=nic->ip6_config.network[i]) return false;
        return true;
    }
    if(!nic->ip6_config.on_link) return false;
    for(unsigned i=0;i<8;i++) if(a[i]!=nic->ip6_config.address[i]) return false;
    return true;
}

static bool ip6_equal(const uint8_t *a,const uint8_t *b) {
    for(unsigned i=0;i<16;i++) if(a[i]!=b[i]) return false;
    return true;
}
static bool ip6_own(struct ip6_interface *nic,const uint8_t *a) {
    if(!ip6_assigned(nic)) return false;
    const uint8_t *own=pd_lan(nic)?pd_router(a):nic->ip6_config.address;
    return own && ip6_equal(a,own);
}
static bool ip6_routed_key(uint32_t id) {
    struct ip6_interface *nic=ip6_iface(id);
    unsigned i=(id&~SRV_IP6_ALT)-SRV_IP6_LINK-1;
    return i<nic->ip6_count && ip6_global(nic->ip6_peers[i].address);
}
static bool ip6_local(uint32_t id) {
    struct ip6_interface *nic=ip6_iface(id);
    if(!SRV_IP6_KEY(id)) return false;
    return id==SRV_IP6_LOOP || (id&~SRV_IP6_ALT)==SRV_IP6_LINK ||
        (ip6_routed_key(id) && ip6_own(nic,nic->ip6_peers[(id&~SRV_IP6_ALT)-SRV_IP6_LINK-1].address));
}
static struct ip6_peer *ip6_peer(uint32_t id) {
    struct ip6_interface *nic=ip6_iface(id);
    unsigned i=(id&~SRV_IP6_ALT)-SRV_IP6_LINK-1;
    return i<nic->ip6_count?&nic->ip6_peers[i]:NULL;
}
static const uint8_t *ip6_address(uint32_t id) {
    struct ip6_interface *nic=ip6_iface(id);
    if(nic!=interfaces && !nic->mac) return NULL;
    if(id==SRV_IP6_LOOP) return ip6_loop;
    if((id&~SRV_IP6_ALT)==SRV_IP6_LINK) return nic->link_probe.state==DAD_READY?nic->ip6_link:NULL;
    struct ip6_peer *p=ip6_peer(id);
    return p?p->address:NULL;
}
static uint32_t ip6_intern(struct ip6_interface *nic,const uint8_t *address,bool create) {
    uint32_t link=SRV_IP6_LINK|(nic==interfaces?0:SRV_IP6_ALT);
    if(ip6_equal(address,ip6_loop)) return SRV_IP6_LOOP;
    if(!ip6_scoped(address) && !ip6_global(address) &&
       !ip6_multicast(address)) return 0;
    if(ip6_equal(address,nic->ip6_link)) return nic->link_probe.state==DAD_READY?link:0;
    for(unsigned i=0;i<nic->ip6_count;i++)
        if(ip6_equal(address,nic->ip6_peers[i].address)) return link+1+i;
    if(!create || nic->ip6_count==sizeof(nic->ip6_peers)/sizeof(*nic->ip6_peers)) return 0;
    copy_bytes(nic->ip6_peers[nic->ip6_count].address,address,16);
    return link+(++nic->ip6_count);
}
/* Prefer a local address or a connected /64 over a default route.
 * Ties and unscoped multicast stay on the primary link. */
static bool ip6_use_secondary(const uint8_t *address) {
    struct ip6_interface *second=&interfaces[1];
    if(!second->mac) return false;
    if(ip6_equal(address,second->ip6_link)) return true;
    if(!ip6_global(address) || !ip6_assigned(second)) return false;
    if(ip6_equal(address,second->ip6_config.address)) return true;
    if(ip6_direct(interfaces,address)) return false;
    if(ip6_direct(second,address)) return true;
    const struct route6_entry *best=NULL;
    for(unsigned i=0;i<count6;i++) {
        const struct route6_entry *r=&routes6[i];
        if(!ip6_assigned(&interfaces[r->link]) ||
           !ip6_valid(interfaces[r->link].ip6_config.router_until)) continue;
        unsigned bit=0;
        while(bit<r->bits && !((address[bit/8]^r->prefix[bit/8])&(128u>>(bit%8)))) bit++;
        if(bit==r->bits && (!best || bit>best->bits || (bit==best->bits && r->metric<best->metric))) best=r;
    }
    if(best) return best->link;
    return ip6_valid(second->ip6_config.router_until) &&
        (!ip6_assigned(interfaces) || !ip6_valid(interfaces->ip6_config.router_until));
}
int64_t net_ipv6_address(bool intern,uint32_t id,uint8_t address[16]) {
    if(!initialized) return SRV_ERR_INVAL;
    struct ip6_interface *nic=ip6_iface(id);
    if(intern) {
        if(id && id!=1 && id!=3) return SRV_ERR_INVAL;
        if(id==3 && !interfaces[1].mac) return SRV_ERR_INVAL;
        if(id==3 || (!id && ip6_use_secondary(address))) nic=&interfaces[1];
        uint32_t key=ip6_intern(nic,address,true);
        return key?(int64_t)key:SRV_ERR_INVAL;
    }
    if(nic!=interfaces && !nic->mac) return SRV_ERR_INVAL;
    if(id==SRV_IP4_ALT_INFO || id==SRV_IP4_PRIMARY_INFO) {
        bool second=id==SRV_IP4_ALT_INFO;
        if(second?!second_online():!local_ip) return SRV_ERR_INVAL;
        clear_bytes(address,16);
        write_be32(address,link_address(second));
        write_be32(address+4,second?second_dns:configured_dns_server());
        write_be32(address+8,link_mask[second]);
        return 0;
    }
    if(id==SRV_IP6_ALT_MAC) {
        clear_bytes(address,16);copy_bytes(address,nic->mac,6);
        return 0;
    }
    const uint8_t *src=id==SRV_IP6_PREFIX_ADDR || id==SRV_IP6_ALT_PREFIX ?
        (ip6_assigned(nic)?nic->ip6_config.address:NULL) :
        (id==SRV_IP6_RESOLVER || id==SRV_IP6_ALT_RESOLVER) ? (ip6_valid(nic->ip6_config.dns_until)?nic->ip6_config.dns:NULL) :
        ip6_address(id);
    if(!src) return SRV_ERR_INVAL;
    copy_bytes(address,src,16);
    return 0;
}

static uint16_t ip6_sum(const uint8_t *ip,uint8_t next,const uint8_t *body,uint16_t n) {
    return checksum_finish(checksum_add_bytes(body,n,checksum_add_bytes(ip+8,32,next+n)));
}
static void ip6_header(uint8_t *ip,const uint8_t *src,const uint8_t *dst,
                       uint8_t next,uint16_t n,uint8_t hops) {
    write_be32(ip,0x60000000);
    write_be16(ip+4,n);
    ip[6]=next;ip[7]=hops?hops:64;
    copy_bytes(ip+8,src,16);copy_bytes(ip+24,dst,16);
}
static bool ip6_emit_from(struct ip6_interface *nic,const uint8_t *source,const uint8_t *mac,const uint8_t *dst,uint8_t next,
                     const uint8_t *body,uint16_t n,uint8_t hops) {
    if(n>1460 || !mac || !dst || !iface_mac(nic)) return false;
    uint8_t frame[1514],*ip=frame+14,*data=ip+40;
    copy_bytes(frame,mac,6);copy_bytes(frame+6,iface_mac(nic),6);write_be16(frame+12,0x86dd);
    ip6_header(ip,source,dst,next,n,hops);
    copy_bytes(data,body,n);
    unsigned offset=next==IP_PROTO_TCP?16:next==IP_PROTO_UDP?6:2;
    write_be16(data+offset,0);
    uint16_t sum=ip6_sum(ip,next,data,next==103 && n>=8 && data[0]==0x21?8:n);
    write_be16(data+offset,!sum && next==IP_PROTO_UDP?0xffff:sum);
    return ip6_transmit(nic,frame,54+n);
}
static bool ip6_emit(struct ip6_interface *nic,const uint8_t *mac,const uint8_t *dst,uint8_t next,
                     const uint8_t *body,uint16_t n,uint8_t hops) {
    if(!dst || nic->link_probe.state!=DAD_READY || (ip6_wide(dst) && !ip6_assigned(nic))) return false;
    const uint8_t *router=pd_lan(nic)?pd_router(dst):NULL;
    const uint8_t *source=router?router:ip6_wide(dst)?nic->ip6_config.address:nic->ip6_link;
    return ip6_emit_from(nic,source,mac,dst,next,body,n,hops);
}

static void solicited_node(uint8_t dst[16],const uint8_t *target) {
    clear_bytes(dst,16);
    dst[0]=0xff;dst[1]=2;dst[11]=1;dst[12]=0xff;
    copy_bytes(dst+13,target+13,3);
}
static bool discovery_send(struct ip6_interface *nic,const uint8_t *src,const uint8_t *dst,const uint8_t *msg,unsigned n) {
    uint8_t mac[6]={0x33,0x33};
    copy_bytes(mac+2,dst+12,4);
    return ip6_emit_from(nic,src,mac,dst,58,msg,n,255);
}

/* One DAD solicitation and one RetransTimer silence interval. The receive
 * worker drains pending frames before publishing a tentative address. */
static void dad_poll(struct ip6_interface *nic,struct dad_probe *probe,const uint8_t *target,uint64_t now,bool drained) {
    if(probe->state==DAD_PENDING) {
        uint8_t dst[16],ns[24]={135};
        solicited_node(dst,target);
        copy_bytes(ns+8,target,16);
        if(discovery_send(nic,unspecified,dst,ns,sizeof(ns))) {
            probe->state=DAD_WAIT;
            probe->deadline=now+1000000;
        }
    } else if(probe->state==DAD_WAIT && drained && now>=probe->deadline) {
        probe->state=DAD_READY;
    }
}
#include "net_dhcp6.inc"
#include "net_pd.inc"
static void discovery_poll(struct ip6_interface *nic,bool drained) {
    uint64_t now=timer_monotonic_us();
    dad_poll(nic,&nic->link_probe,nic->ip6_link,now,drained);
    if(nic->link_probe.state!=DAD_READY) return;
    dh6_poll(nic,now);
    pd_poll(nic,now,drained);
    if(!pd_lan(nic) && ip6_valid(nic->ip6_config.prefix_until)) dad_poll(nic,&nic->prefix_probe,nic->ip6_config.address,now,drained);
    if(pd_lan(nic) || ip6_valid(nic->ip6_config.router_until)) { nic->rs_sent=0;return; }
    if(nic->rs_sent<3 && now>=nic->next_rs) {
        static const uint8_t routers[16]={0xff,2,[15]=2};
        uint8_t rs[16]={133,[8]=1,1};
        copy_bytes(rs+10,iface_mac(nic),6);
        if(discovery_send(nic,nic->ip6_link,routers,rs,sizeof(rs))) nic->rs_sent++;
        nic->next_rs=now+4000000;
    }
}

/* Handle DAD before ordinary unicast source filtering. A tentative
 * address must neither answer solicitations nor appear as a source. */
static bool dad_input(struct ip6_interface *nic,const uint8_t *ip,const uint8_t *msg,uint16_t n) {
    const uint8_t *src=ip+8,*dst=ip+24,*target=msg+8;
    if(n<24 || ip[7]!=255 || msg[1] || (msg[0]!=135 && msg[0]!=136)) return false;
    struct dad_probe *probe=ip6_equal(target,nic->ip6_link)?&nic->link_probe:
        pd_lan(nic)?pd_probe(target):
        ip6_valid(nic->ip6_config.prefix_until) && ip6_equal(target,nic->ip6_config.address)?&nic->prefix_probe:NULL;
    if(!probe) return false;
    bool ns=msg[0]==135;
    if(ns && !ip6_equal(src,unspecified)) return probe->state!=DAD_READY;
    uint8_t group[16];
    solicited_node(group,target);
    if(ns && !ip6_equal(dst,group)) return true;
    if(!ns && (ip6_equal(src,unspecified) || src[0]==255 ||
       (!ip6_equal(dst,all_nodes) && !ip6_equal(dst,target)) ||
       (dst[0]==255 && (msg[4]&0x40)))) return true;
    for(unsigned off=24;off<n;) {
        if(n-off<2 || !msg[off+1] || (ns && msg[off]==1)) return true;
        off+=8u*msg[off+1];
        if(off>n) return true;
    }
    if(probe->state==DAD_WAIT || probe->state==DAD_PENDING) probe->state=DAD_DUPLICATE;
    else if(ns && probe->state==DAD_READY) {
        uint8_t na[32]={136,[4]=0x20,[24]=2,1};
        copy_bytes(na+8,target,16);
        copy_bytes(na+26,iface_mac(nic),6);
        (void)discovery_send(nic,target,all_nodes,na,sizeof(na));
    }
    return true;
}

/* Commit only after validating all option lengths. Lifetimes are seconds. */
static void ip6_advert(struct ip6_interface *nic,const uint8_t *src,const uint8_t *mac,const uint8_t *data,uint16_t n) {
    if(n<16 || !ip6_scoped(src)) return;
    const uint8_t *prefix=NULL,*dns=NULL;
    for(unsigned off=16;off<n;) {
        if(n-off<2) return;
        const uint8_t *opt=data+off;
        unsigned size=8u*opt[1];
        if(!size || size>n-off) return;
        if(opt[0]==3 && size==32 && opt[2]==64 && (opt[3]&(auto6[nic!=interfaces]?128:64)) &&
           ip6_global(opt+16) && read_be32(opt+8)<=read_be32(opt+4)) prefix=opt;
        if(opt[0]==25 && size>=24 && (opt[1]&1) &&
           (ip6_scoped(opt+8) || ip6_global(opt+8))) dns=opt;
        off+=size;
    }
    uint64_t now=timer_monotonic_us();
    uint16_t lifetime=read_be16(data+6);
    if(lifetime || ip6_equal(src,nic->ip6_config.router)) {
        copy_bytes(nic->ip6_config.router,src,16);
        copy_bytes(nic->ip6_config.mac,mac,6);
        nic->ip6_config.router_until=now+1000000ull*lifetime;
    }
    if(prefix && auto6[nic!=interfaces]) {
        copy_bytes(nic->ip6_config.network,prefix+16,8);
        nic->ip6_config.network_until=now+1000000ull*read_be32(prefix+4);
    } else if(prefix) {
        bool changed=!ip6_valid(nic->ip6_config.prefix_until);
        for(unsigned i=0;i<8;i++) if(nic->ip6_config.address[i]!=prefix[i+16]) changed=true;
        if(changed) nic->prefix_probe.state=DAD_PENDING;
        copy_bytes(nic->ip6_config.address,prefix+16,8);
        copy_bytes(nic->ip6_config.address+8,nic->ip6_link+8,8);
        nic->ip6_config.on_link=(prefix[3]&128)!=0;
        nic->ip6_config.prefix_until=now+1000000ull*read_be32(prefix+4);
    }
    if(dns && (!auto6[nic!=interfaces] || !ip6_valid(nic->ip6_config.dns_until))) {
        copy_bytes(nic->ip6_config.dns,dns+8,16);
        nic->ip6_config.dns_until=now+1000000ull*read_be32(dns+4);
    }
}

static int64_t ip6_route(uint32_t id,uint8_t mac[6],bool dontwait) {
    struct ip6_interface *nic=ip6_iface(id);
    if(nic!=interfaces && !nic->mac) return -1;
    if(id!=SRV_IP6_LOOP && nic->link_probe.state!=DAD_READY) return -1;
    if(ip6_local(id)) { clear_bytes(mac,6);return 0; }
    struct ip6_peer *peer=ip6_peer(id);
    if(!peer) return -1;
    if(peer->address[0]==0xff) {
        mac[0]=mac[1]=0x33;copy_bytes(mac+2,peer->address+12,4);
        return 0;
    }
    if(ip6_global(peer->address)) {
        if(!ip6_assigned(nic)) return -1;
        if(!ip6_direct(nic,peer->address)) {
            if(!ip6_valid(nic->ip6_config.router_until)) return -1;
            copy_bytes(mac,nic->ip6_config.mac,6);
            return 0;
        }
    }
    if(!__atomic_load_n(&peer->resolved,__ATOMIC_ACQUIRE)) {
        uint8_t dst[16]={0xff,2,[11]=1,[12]=0xff},group[6]={0x33,0x33,0xff};
        uint8_t ns[32]={135,[24]=1,[25]=1};
        copy_bytes(group+3,peer->address+13,3);
        copy_bytes(dst+13,peer->address+13,3);
        copy_bytes(ns+8,peer->address,16);copy_bytes(ns+26,iface_mac(nic),6);
        if(!ip6_emit(nic,group,dst,58,ns,sizeof(ns),255)) return -1;
        if(dontwait) return SRV_ERR_AGAIN;
        uint64_t start=timer_ticks();
        while(!__atomic_load_n(&peer->resolved,__ATOMIC_ACQUIRE)) {
            if(timer_ticks()-start>=100 || process_should_exit_current()) return -1;
            scheduler_yield();
        }
    }
    copy_bytes(mac,peer->mac,6);
    return 0;
}
#include "net_mroute.inc"
#include "net_multicast.inc"

static void ip6_receive(struct ip6_interface *nic,const uint8_t *frame,uint16_t size,bool local) {
    if(size<54) return;
    const uint8_t *ip=frame+14,*src=ip+8,*dst=ip+24,*data=ip+40;
    uint16_t n=read_be16(ip+4);
    if(ip[0]>>4!=6 || !ip[7] || n>1460 || n+54>size || n<8) return;
    if(!local && ip[6]==0 && !managed_worker && !bounded_connection.started) {
        mld_query(nic,ip,n);
        return;
    }
    /* Multicast transit does not terminate the transport. Keep control
     * traffic on its own path and never deliver transit bytes locally. */
    if(!local && pim_sm && routable_group(true,dst) && ip[6]!=58 && ip[6]!=17 && ip[6]!=103 &&
       ip[6]!=44 && ip[6]!=43 && ip[6]!=60 && ip[6]!=50 && ip[6]!=51) {
        bool link=nic!=interfaces;
        if(!managed_worker && !bounded_connection.started && !(frame[6]&1) &&
           !mac_equals(frame+6,iface_mac(nic)) && ip[7]>1 && pim_group(true,dst) &&
           ip6_global(src) && !pim_local(true,src) && ip6_assigned(nic) &&
           ip6_assigned(&interfaces[!link]) && !ip6_direct(&interfaces[!link],src) &&
           pim_forward(true,link,ip,40+n,ip6_direct(nic,src)))
            pim_copy(true,!link,ip,40+n);
        return;
    }
    if(ip6_sum(ip,ip[6],data,n)!=0 && !(ip[6]==103 && data[0]==0x21 && !ip6_sum(ip,103,data,8))) return;
    if(ip[6]==103 && !local && (managed_worker || bounded_connection.started ||
       (frame[6]&1) || mac_equals(frame+6,iface_mac(nic)))) return;
    if(ip[6]==103 && !local && data[0]!=0x20 && dst[0]!=255) {
        pim_control(true,nic!=interfaces,src,dst,frame+6,data,n);
        return;
    }
    if(ip[6]==103 && !local && ip[7]==1 && ip6_equal(dst,pim_all6)) {
        pim_receive(true,nic!=interfaces,src,data,n,frame+6);
        return;
    }
    bool global=ip6_own(nic,dst);
    bool unicast=ip6_equal(dst,nic->ip6_link) || global;
    bool multicast=ip6_multicast(dst) && ip[6]==IP_PROTO_UDP;
    if(!local) {
        if(managed_worker || bounded_connection.started || (frame[6]&1) ||
           mac_equals(frame+6,iface_mac(nic))) return;
        if(ip[6]==58 && dad_input(nic,ip,data,n)) return;
        if(nic->link_probe.state!=DAD_READY || ip6_equal(src,ip6_loop) || ip6_equal(src,nic->ip6_link) ||
           ip6_own(nic,src)) return;
        if(ip[6]==17 && read_be16(data+2)==546 && (auto6[nic!=interfaces] || pd_up==(unsigned)(nic!=interfaces)) &&
           ip6_equal(dst,nic->ip6_link) && (ip6_scoped(src) || ip6_global(src))) {
            if(pd_up==(unsigned)(nic!=interfaces) && n>=12 && (read_be32(data+8)&0xffffff)==pd.client.xid)
                pd_input(data,n);
            else dh6_input(nic,data,n);
            return;
        }
        if(ip[6]==58 && ip[7]==255 && data[0]==134 && !data[1] &&
           (unicast || ip6_equal(dst,all_nodes))) {
            if(!pd_lan(nic)) ip6_advert(nic,src,frame+6,data,n);
            return;
        }
        if(ip[6]==58 && ip[7]==255 && data[0]==133 && !data[1] && pd_lan(nic) &&
           ip6_scoped(src) && ip6_assigned(nic) && (unicast || ip6_equal(dst,(const uint8_t[16]){255,2,[15]=2}))) {
            pd.advertise=0;
            return;
        }
        if(ip[6]==58 && ip[7]==255 && n>=24 && !data[1]) {
            if(data[0]==135 && (ip6_equal(data+8,nic->ip6_link) ||
               ip6_own(nic,data+8))) {
                uint8_t na[32]={136,[4]=0x60,[24]=2,[25]=1};
                copy_bytes(na+8,data+8,16);copy_bytes(na+26,iface_mac(nic),6);
                if(ip6_scoped(src) || ip6_global(src))
                    (void)ip6_emit_from(nic,data+8,frame+6,src,58,na,sizeof(na),255);
            } else if(data[0]==136 && unicast && (data[4]&0x40) && ip6_equal(src,data+8)) {
                pd_resolved(nic,src,frame+6);
                struct ip6_peer *p=ip6_peer(ip6_intern(nic,src,false));
                if(p && !p->resolved) {
                    copy_bytes(p->mac,frame+6,6);
                    __atomic_store_n(&p->resolved,true,__ATOMIC_RELEASE);
                }
            }
            return;
        }
        if(!unicast && (ip[6]==17 || ip[6]==6 || (ip[6]==58 && (data[0]==128 || data[0]==129))) &&
           ip6_global(dst) && (ip[6]!=17 || (read_be16(data+4)==n && read_be16(data+6)))) {
            pd_forward(nic,frame,n);
            return;
        }
        if((!unicast && !multicast) || (!ip6_scoped(src) && !ip6_global(src)) ||
           (unicast && global!=ip6_global(src))) return;
        if(ip[6]==58 && data[0]==128 && !data[1]) {
            uint8_t reply[1460];copy_bytes(reply,data,n);reply[0]=129;
            (void)ip6_emit_from(nic,global?dst:nic->ip6_link,frame+6,src,58,reply,n,64);
            return;
        }
    }
    if(ip[6]!=IP_PROTO_TCP && ip[6]!=IP_PROTO_UDP) return;
    if(ip[6]==IP_PROTO_UDP && (read_be16(data+4)!=n || !read_be16(data+6))) return;
    uint16_t port=read_be16(data+2);
    if(multicast && !local && (net_ip6_mroute || dynamic_multicast) && (dst[1]&15)==14 &&
       ip[7]>1 && ip6_global(src) && ip6_assigned(nic)) {
        bool second=nic!=interfaces,direct=ip6_direct(nic,src);
        struct ip6_interface *out=&interfaces[!second];
        if(iface_mac(out) && ip6_assigned(out) && !ip6_direct(out,src) &&
           (dynamic_multicast?pim_forward(true,second,ip,40+n,direct):direct))
            pim_copy(true,!second,ip,40+n);
    }
    if(multicast) {
        uint32_t group=ip6_intern(nic,dst,false);
        if(!group || !udp_member(find_udp_family(port,SRV_IP6_ONLY),group,ip6_intern(nic,src,false))) return;
    }
    bool listening=ip[6]==IP_PROTO_UDP?find_udp_family(port,SRV_IP6_ONLY)!=NULL:
        (n>=20 && (data[13]&TCP_SYN) && find_listener_for_port(port) &&
         (find_listener_for_port(port)->families&SRV_IP6_ONLY));
    uint32_t key=ip6_intern(nic,src,listening);
    if(!key) return;
    if(ip[6]==IP_PROTO_UDP) udp_deliver(port,key,read_be16(data),data+8,n-8);
    else handle_tcp(frame,size,ip,40,n,key);
}

static void receive_ipv4(const uint8_t *frame,uint16_t length,bool second);
static void secondary_receive(const uint8_t *frame,uint16_t n) {
    struct ip6_interface *nic=&interfaces[1];
    if(n<14 || (!mac_equals(frame,nic->mac) && !(frame[0]&1))) return;
    uint16_t type=read_be16(frame+12);
    if(type==0x86dd) {
        uint64_t irq=bounded_connection_lock();
        ip6_receive(nic,frame,n,false);
        bounded_connection_unlock(irq);
    } else if(second_online() || clients[1].enabled) {
        if(type==ETH_TYPE_ARP && second_online()) receive_arp(frame,n,true);
        if(type==ETH_TYPE_IPV4) receive_ipv4(frame,n,true);
    }
}
