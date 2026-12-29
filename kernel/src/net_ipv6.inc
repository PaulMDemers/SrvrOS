/* IPv6 on a single Ethernet interface with one advertised prefix and router. Address
 * slots are never reassigned underneath open sockets or queued packets. */
static const uint8_t ip6_loop[16]={ [15]=1 };
static uint8_t ip6_link[16];
struct ip6_peer { uint8_t address[16],mac[6]; bool resolved; };
static struct ip6_peer ip6_peers[128];
static unsigned ip6_count;
static struct {
    uint8_t address[16],router[16],mac[6],dns[16];
    uint64_t prefix_until,router_until,dns_until;
    bool on_link;
} ip6_config;

static bool ip6_valid(uint64_t until) {
    return until && timer_monotonic_us()<until;
}
enum dad_state { DAD_READY, DAD_PENDING, DAD_WAIT, DAD_DUPLICATE };
struct dad_probe { enum dad_state state; uint64_t deadline; };
static struct dad_probe link_probe,prefix_probe;
static uint64_t next_rs;
static unsigned rs_sent;
static const uint8_t all_nodes[16]={0xff,2,[15]=1};
static const uint8_t unspecified[16];

static bool ip6_assigned(void) {
    return link_probe.state==DAD_READY && prefix_probe.state==DAD_READY &&
        ip6_valid(ip6_config.prefix_until);
}
static bool ip6_global(const uint8_t *a) {
    return (a[0]&0xe0)==0x20 || (a[0]&0xfe)==0xfc;
}
static bool ip6_scoped(const uint8_t *a) {
    if(a[0]!=0xfe || a[1]!=0x80) return false;
    for(unsigned i=2;i<8;i++) if(a[i]) return false;
    return true;
}
static bool ip6_direct(const uint8_t *a) {
    if(!ip6_config.on_link) return false;
    for(unsigned i=0;i<8;i++) if(a[i]!=ip6_config.address[i]) return false;
    return true;
}

static bool ip6_equal(const uint8_t *a,const uint8_t *b) {
    for(unsigned i=0;i<16;i++) if(a[i]!=b[i]) return false;
    return true;
}
static bool ip6_routed_key(uint32_t id) {
    unsigned i=id-SRV_IP6_LINK-1;
    return i<ip6_count && ip6_global(ip6_peers[i].address);
}
static bool ip6_local(uint32_t id) {
    return id==SRV_IP6_LOOP || id==SRV_IP6_LINK ||
        (ip6_routed_key(id) && ip6_assigned() &&
         ip6_equal(ip6_peers[id-SRV_IP6_LINK-1].address,ip6_config.address));
}
static struct ip6_peer *ip6_peer(uint32_t id) {
    unsigned i=id-SRV_IP6_LINK-1;
    return i<ip6_count?&ip6_peers[i]:NULL;
}
static const uint8_t *ip6_address(uint32_t id) {
    if(id==SRV_IP6_LOOP) return ip6_loop;
    if(id==SRV_IP6_LINK) return link_probe.state==DAD_READY?ip6_link:NULL;
    struct ip6_peer *p=ip6_peer(id);
    return p?p->address:NULL;
}
static uint32_t ip6_intern(const uint8_t *address,bool create) {
    if(ip6_equal(address,ip6_loop)) return SRV_IP6_LOOP;
    if(!ip6_scoped(address) && !ip6_global(address) &&
       !(address[0]==0xff && (address[1]&15)==2)) return 0;
    if(ip6_equal(address,ip6_link)) return link_probe.state==DAD_READY?SRV_IP6_LINK:0;
    for(unsigned i=0;i<ip6_count;i++)
        if(ip6_equal(address,ip6_peers[i].address)) return SRV_IP6_LINK+1+i;
    if(!create || ip6_count==sizeof(ip6_peers)/sizeof(*ip6_peers)) return 0;
    copy_bytes(ip6_peers[ip6_count].address,address,16);
    return SRV_IP6_LINK+(++ip6_count);
}
int64_t net_ipv6_address(bool intern,uint32_t id,uint8_t address[16]) {
    if(!initialized) return SRV_ERR_INVAL;
    if(intern) {
        uint32_t key=ip6_intern(address,true);
        return key?(int64_t)key:SRV_ERR_INVAL;
    }
    const uint8_t *src=id==SRV_IP6_PREFIX_ADDR ?
        (ip6_assigned()?ip6_config.address:NULL) :
        id==SRV_IP6_RESOLVER ? (ip6_valid(ip6_config.dns_until)?ip6_config.dns:NULL) :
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
static bool ip6_emit_from(const uint8_t *source,const uint8_t *mac,const uint8_t *dst,uint8_t next,
                     const uint8_t *body,uint16_t n,uint8_t hops) {
    if(n>1460 || !mac || !dst || !local_mac) return false;
    uint8_t frame[1514],*ip=frame+14,*data=ip+40;
    copy_bytes(frame,mac,6);copy_bytes(frame+6,local_mac,6);write_be16(frame+12,0x86dd);
    ip6_header(ip,source,dst,next,n,hops);
    copy_bytes(data,body,n);
    unsigned offset=next==IP_PROTO_TCP?16:next==IP_PROTO_UDP?6:2;
    write_be16(data+offset,0);
    uint16_t sum=ip6_sum(ip,next,data,n);
    write_be16(data+offset,!sum && next==IP_PROTO_UDP?0xffff:sum);
    return send_ethernet(frame,54+n);
}
static bool ip6_emit(const uint8_t *mac,const uint8_t *dst,uint8_t next,
                     const uint8_t *body,uint16_t n,uint8_t hops) {
    if(!dst || link_probe.state!=DAD_READY || (ip6_global(dst) && !ip6_assigned())) return false;
    return ip6_emit_from(ip6_global(dst)?ip6_config.address:ip6_link,mac,dst,next,body,n,hops);
}

static void solicited_node(uint8_t dst[16],const uint8_t *target) {
    clear_bytes(dst,16);
    dst[0]=0xff;dst[1]=2;dst[11]=1;dst[12]=0xff;
    copy_bytes(dst+13,target+13,3);
}
static bool discovery_send(const uint8_t *src,const uint8_t *dst,const uint8_t *msg,unsigned n) {
    uint8_t mac[6]={0x33,0x33};
    copy_bytes(mac+2,dst+12,4);
    return ip6_emit_from(src,mac,dst,58,msg,n,255);
}

/* One DAD solicitation and one RetransTimer silence interval. The receive
 * worker drains pending frames before publishing a tentative address. */
static void dad_poll(struct dad_probe *probe,const uint8_t *target,uint64_t now,bool drained) {
    if(probe->state==DAD_PENDING) {
        uint8_t dst[16],ns[24]={135};
        solicited_node(dst,target);
        copy_bytes(ns+8,target,16);
        if(discovery_send(unspecified,dst,ns,sizeof(ns))) {
            probe->state=DAD_WAIT;
            probe->deadline=now+1000000;
        }
    } else if(probe->state==DAD_WAIT && drained && now>=probe->deadline) {
        probe->state=DAD_READY;
    }
}
static void discovery_poll(bool drained) {
    uint64_t now=timer_monotonic_us();
    dad_poll(&link_probe,ip6_link,now,drained);
    if(link_probe.state!=DAD_READY) return;
    if(ip6_valid(ip6_config.prefix_until)) dad_poll(&prefix_probe,ip6_config.address,now,drained);
    if(ip6_valid(ip6_config.router_until)) { rs_sent=0;return; }
    if(rs_sent<3 && now>=next_rs) {
        static const uint8_t routers[16]={0xff,2,[15]=2};
        uint8_t rs[16]={133,[8]=1,1};
        copy_bytes(rs+10,local_mac,6);
        if(discovery_send(ip6_link,routers,rs,sizeof(rs))) rs_sent++;
        next_rs=now+4000000;
    }
}

/* Handle DAD before ordinary unicast source filtering. A tentative
 * address must neither answer solicitations nor appear as a source. */
static bool dad_input(const uint8_t *ip,const uint8_t *msg,uint16_t n) {
    const uint8_t *src=ip+8,*dst=ip+24,*target=msg+8;
    if(n<24 || ip[7]!=255 || msg[1] || (msg[0]!=135 && msg[0]!=136)) return false;
    struct dad_probe *probe=ip6_equal(target,ip6_link)?&link_probe:
        ip6_valid(ip6_config.prefix_until) && ip6_equal(target,ip6_config.address)?&prefix_probe:NULL;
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
        copy_bytes(na+26,local_mac,6);
        (void)discovery_send(target,all_nodes,na,sizeof(na));
    }
    return true;
}

/* Commit only after validating all option lengths. Lifetimes are seconds. */
static void ip6_advert(const uint8_t *src,const uint8_t *mac,const uint8_t *data,uint16_t n) {
    if(n<16 || !ip6_scoped(src)) return;
    const uint8_t *prefix=NULL,*dns=NULL;
    for(unsigned off=16;off<n;) {
        if(n-off<2) return;
        const uint8_t *opt=data+off;
        unsigned size=8u*opt[1];
        if(!size || size>n-off) return;
        if(opt[0]==3 && size==32 && opt[2]==64 && (opt[3]&64) &&
           ip6_global(opt+16) && read_be32(opt+8)<=read_be32(opt+4)) prefix=opt;
        if(opt[0]==25 && size>=24 && (opt[1]&1) &&
           (ip6_scoped(opt+8) || ip6_global(opt+8))) dns=opt;
        off+=size;
    }
    uint64_t now=timer_monotonic_us();
    uint16_t lifetime=read_be16(data+6);
    if(lifetime || ip6_equal(src,ip6_config.router)) {
        copy_bytes(ip6_config.router,src,16);
        copy_bytes(ip6_config.mac,mac,6);
        ip6_config.router_until=now+1000000ull*lifetime;
    }
    if(prefix) {
        bool changed=!ip6_valid(ip6_config.prefix_until);
        for(unsigned i=0;i<8;i++) if(ip6_config.address[i]!=prefix[i+16]) changed=true;
        if(changed) prefix_probe.state=DAD_PENDING;
        copy_bytes(ip6_config.address,prefix+16,8);
        copy_bytes(ip6_config.address+8,ip6_link+8,8);
        ip6_config.on_link=(prefix[3]&128)!=0;
        ip6_config.prefix_until=now+1000000ull*read_be32(prefix+4);
    }
    if(dns) {
        copy_bytes(ip6_config.dns,dns+8,16);
        ip6_config.dns_until=now+1000000ull*read_be32(dns+4);
    }
}

static int64_t ip6_route(uint32_t id,uint8_t mac[6],bool dontwait) {
    if(id!=SRV_IP6_LOOP && link_probe.state!=DAD_READY) return -1;
    if(ip6_local(id)) { clear_bytes(mac,6);return 0; }
    struct ip6_peer *peer=ip6_peer(id);
    if(!peer) return -1;
    if(peer->address[0]==0xff) {
        mac[0]=mac[1]=0x33;copy_bytes(mac+2,peer->address+12,4);
        return 0;
    }
    if(ip6_global(peer->address)) {
        if(!ip6_assigned()) return -1;
        if(!ip6_direct(peer->address)) {
            if(!ip6_valid(ip6_config.router_until)) return -1;
            copy_bytes(mac,ip6_config.mac,6);
            return 0;
        }
    }
    if(!__atomic_load_n(&peer->resolved,__ATOMIC_ACQUIRE)) {
        uint8_t dst[16]={0xff,2,[11]=1,[12]=0xff},group[6]={0x33,0x33,0xff};
        uint8_t ns[32]={135,[24]=1,[25]=1};
        copy_bytes(group+3,peer->address+13,3);
        copy_bytes(dst+13,peer->address+13,3);
        copy_bytes(ns+8,peer->address,16);copy_bytes(ns+26,local_mac,6);
        if(!ip6_emit(group,dst,58,ns,sizeof(ns),255)) return -1;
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
#include "net_multicast.inc"

static void ip6_receive(const uint8_t *frame,uint16_t size,bool local) {
    if(size<54) return;
    const uint8_t *ip=frame+14,*src=ip+8,*dst=ip+24,*data=ip+40;
    uint16_t n=read_be16(ip+4);
    if(ip[0]>>4!=6 || !ip[7] || n>1460 || n+54>size || n<8) return;
    if(!local && ip[6]==0 && !managed_worker && !bounded_connection.started) {
        mld_query(ip,n);
        return;
    }
    if(ip6_sum(ip,ip[6],data,n)!=0) return;
    bool global=ip6_assigned() && ip6_equal(dst,ip6_config.address);
    bool unicast=ip6_equal(dst,ip6_link) || global;
    bool multicast=dst[0]==0xff && (dst[1]&15)==2 && ip[6]==IP_PROTO_UDP;
    if(!local) {
        if(managed_worker || bounded_connection.started || (frame[6]&1) ||
           mac_equals(frame+6,local_mac)) return;
        if(ip[6]==58 && dad_input(ip,data,n)) return;
        if(link_probe.state!=DAD_READY || ip6_equal(src,ip6_loop) || ip6_equal(src,ip6_link) ||
           (ip6_assigned() && ip6_equal(src,ip6_config.address))) return;
        if(ip[6]==58 && ip[7]==255 && data[0]==134 && !data[1] &&
           (unicast || ip6_equal(dst,all_nodes))) {
            ip6_advert(src,frame+6,data,n);
            return;
        }
        if(ip[6]==58 && ip[7]==255 && n>=24 && !data[1]) {
            if(data[0]==135 && (ip6_equal(data+8,ip6_link) ||
               (ip6_assigned() && ip6_equal(data+8,ip6_config.address)))) {
                uint8_t na[32]={136,[4]=0x60,[24]=2,[25]=1};
                copy_bytes(na+8,data+8,16);copy_bytes(na+26,local_mac,6);
                if(ip6_scoped(src) || ip6_global(src))
                    (void)ip6_emit_from(data+8,frame+6,src,58,na,sizeof(na),255);
            } else if(data[0]==136 && unicast && (data[4]&0x40) && ip6_equal(src,data+8)) {
                struct ip6_peer *p=ip6_peer(ip6_intern(src,false));
                if(p && !p->resolved) {
                    copy_bytes(p->mac,frame+6,6);
                    __atomic_store_n(&p->resolved,true,__ATOMIC_RELEASE);
                }
            }
            return;
        }
        if((!unicast && !multicast) || (!ip6_scoped(src) && !ip6_global(src)) ||
           (unicast && global!=ip6_global(src))) return;
        if(ip[6]==58 && data[0]==128 && !data[1]) {
            uint8_t reply[1460];copy_bytes(reply,data,n);reply[0]=129;
            (void)ip6_emit(frame+6,src,58,reply,n,64);
            return;
        }
    }
    if(ip[6]!=IP_PROTO_TCP && ip[6]!=IP_PROTO_UDP) return;
    if(ip[6]==IP_PROTO_UDP && (read_be16(data+4)!=n || !read_be16(data+6))) return;
    uint16_t port=read_be16(data+2);
    if(multicast) {
        uint32_t group=ip6_intern(dst,false);
        if(!group || !udp_member(find_udp_family(port,SRV_IP6_ONLY),group,ip6_intern(src,false))) return;
    }
    bool listening=ip[6]==IP_PROTO_UDP?find_udp_family(port,SRV_IP6_ONLY)!=NULL:
        (n>=20 && (data[13]&TCP_SYN) && find_listener_for_port(port) &&
         (find_listener_for_port(port)->families&SRV_IP6_ONLY));
    uint32_t key=ip6_intern(src,listening);
    if(!key) return;
    if(ip[6]==IP_PROTO_UDP) udp_deliver(port,key,read_be16(data),data+8,n-8);
    else handle_tcp(frame,size,ip,40,n,key);
}
