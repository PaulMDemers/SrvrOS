/* IPv6 unicast for the loopback and the attached Ethernet link. Address
 * slots are never reassigned underneath open sockets or queued packets. */
static const uint8_t ip6_loop[16]={ [15]=1 };
static uint8_t ip6_link[16];
struct ip6_peer { uint8_t address[16],mac[6]; bool resolved; };
static struct ip6_peer ip6_peers[128];
static unsigned ip6_count;

static bool ip6_equal(const uint8_t *a,const uint8_t *b) {
    for(unsigned i=0;i<16;i++) if(a[i]!=b[i]) return false;
    return true;
}
static bool ip6_local(uint32_t id) {
    return id==SRV_IP6_LOOP || id==SRV_IP6_LINK;
}
static struct ip6_peer *ip6_peer(uint32_t id) {
    unsigned i=id-SRV_IP6_LINK-1;
    return i<ip6_count?&ip6_peers[i]:NULL;
}
static const uint8_t *ip6_address(uint32_t id) {
    if(id==SRV_IP6_LOOP) return ip6_loop;
    if(id==SRV_IP6_LINK) return ip6_link;
    struct ip6_peer *p=ip6_peer(id);
    return p?p->address:NULL;
}
static uint32_t ip6_intern(const uint8_t *address,bool create) {
    if(ip6_equal(address,ip6_loop)) return SRV_IP6_LOOP;
    if(address[0]!=0xfe || address[1]!=0x80) return 0;
    for(unsigned i=2;i<8;i++) if(address[i]) return 0;
    if(ip6_equal(address,ip6_link)) return SRV_IP6_LINK;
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
    const uint8_t *src=ip6_address(id);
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
static bool ip6_emit(const uint8_t *mac,const uint8_t *dst,uint8_t next,
                     const uint8_t *body,uint16_t n,uint8_t hops) {
    if(n>1460 || !mac || !dst || !local_mac) return false;
    uint8_t frame[1514],*ip=frame+14,*data=ip+40;
    copy_bytes(frame,mac,6);copy_bytes(frame+6,local_mac,6);write_be16(frame+12,0x86dd);
    ip6_header(ip,ip6_link,dst,next,n,hops);
    copy_bytes(data,body,n);
    unsigned offset=next==IP_PROTO_TCP?16:next==IP_PROTO_UDP?6:2;
    write_be16(data+offset,0);
    uint16_t sum=ip6_sum(ip,next,data,n);
    write_be16(data+offset,!sum && next==IP_PROTO_UDP?0xffff:sum);
    return send_ethernet(frame,54+n);
}
static int64_t ip6_route(uint32_t id,uint8_t mac[6],bool dontwait) {
    if(ip6_local(id)) { clear_bytes(mac,6);return 0; }
    struct ip6_peer *peer=ip6_peer(id);
    if(!peer) return -1;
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
static void ip6_receive(const uint8_t *frame,uint16_t size,bool local) {
    if(size<54) return;
    const uint8_t *ip=frame+14,*src=ip+8,*dst=ip+24,*data=ip+40;
    uint16_t n=read_be16(ip+4);
    if(ip[0]>>4!=6 || !ip[7] || n>1460 || n+54>size || n<8 ||
       ip6_sum(ip,ip[6],data,n)!=0) return;
    bool unicast=ip6_equal(dst,ip6_link);
    if(!local) {
        if(managed_worker || bounded_connection.started || (frame[6]&1) ||
           ip6_equal(src,ip6_loop) || ip6_equal(src,ip6_link)) return;
        if(ip[6]==58 && ip[7]==255 && n>=24 && !data[1]) {
            if(data[0]==135 && ip6_equal(data+8,ip6_link)) {
                uint8_t na[32]={136,[4]=0x60,[24]=2,[25]=1};
                copy_bytes(na+8,ip6_link,16);copy_bytes(na+26,local_mac,6);
                if(src[0]==0xfe && src[1]==0x80)
                    (void)ip6_emit(frame+6,src,58,na,sizeof(na),255);
            } else if(data[0]==136 && unicast && (data[4]&0x40) && ip6_equal(src,data+8)) {
                struct ip6_peer *p=ip6_peer(ip6_intern(src,false));
                if(p && !p->resolved) {
                    copy_bytes(p->mac,frame+6,6);
                    __atomic_store_n(&p->resolved,true,__ATOMIC_RELEASE);
                }
            }
            return;
        }
        if(!unicast || src[0]!=0xfe || src[1]!=0x80) return;
        if(ip[6]==58 && data[0]==128 && !data[1]) {
            uint8_t reply[1460];copy_bytes(reply,data,n);reply[0]=129;
            (void)ip6_emit(frame+6,src,58,reply,n,64);
            return;
        }
    }
    if(ip[6]!=IP_PROTO_TCP && ip[6]!=IP_PROTO_UDP) return;
    if(ip[6]==IP_PROTO_UDP && (read_be16(data+4)!=n || !read_be16(data+6))) return;
    uint16_t port=read_be16(data+2);
    bool listening=ip[6]==IP_PROTO_UDP?find_udp_family(port,SRV_IP6_ONLY)!=NULL:
        (n>=20 && (data[13]&TCP_SYN) && find_listener_for_port(port) &&
         (find_listener_for_port(port)->families&SRV_IP6_ONLY));
    uint32_t key=ip6_intern(src,listening);
    if(!key) return;
    if(ip[6]==IP_PROTO_UDP) udp_deliver(port,key,read_be16(data),data+8,n-8);
    else handle_tcp(frame,size,ip,40,n,key);
}
