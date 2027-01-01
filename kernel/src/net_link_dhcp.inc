/* Worker-owned DHCP clients for ordinary Ethernet. The bounded/managed
 * DHCP path has separate ownership, retry and hardware admission rules. */
enum lease_phase { LINK_SELECT,LINK_REQUEST,LINK_BOUND,LINK_RENEW,LINK_REBIND };
struct link_client {
    enum lease_phase phase;
    uint32_t xid,offer,server;
    uint8_t server_mac[6];
    uint64_t next,t1,t2,end;
    unsigned retries;
    bool enabled;
};
static struct link_client clients[2];
static uint32_t fixed_second_dns;
static void lease_changed(bool second);
static void lease_publish(bool second,uint32_t ip,uint32_t mask,uint32_t router,uint32_t dns) {
    uint64_t irq=bounded_connection_lock();
    if(ip!=link_address(second) || mask!=link_mask[second] || router!=lease_gateway[second]) {
        if(link_address(second)) lease_changed(second);
        clear_bytes((uint8_t *)(second?second_arp:arp_cache),sizeof(arp_cache));
    }
    link_mask[second]=mask;
    lease_gateway[second]=router;
    if(second) {
        second_address=ip;
        write_be32(second_bytes,ip);
        second_dns=fixed_second_dns?fixed_second_dns:dns;
    } else {
        local_ip=ip;write_be32(local_ip_bytes,ip);
        write_be32(dhcp_router_ip_bytes,router);
        write_be32(dhcp_dns_ip_bytes,dns);
        dhcp_configured=ip!=0;
    }
    bounded_connection_unlock(irq);
}
static void lease_restart(bool second,uint64_t now) {
    struct link_client *c=&clients[second];
    lease_publish(second,0,0xffffff00u,0,0);
    c->phase=LINK_SELECT;c->server=c->offer=0;
    c->xid+=0x1021;c->next=now;c->retries=0;
}
static void lease_init(bool ordinary) {
    fixed_second_dns=second_dns;
    for(unsigned i=0;i<2;i++) {
        const uint8_t *mac=i?second_mac:local_mac;
        clients[i]=(struct link_client){.enabled=ordinary && auto4[i] && mac};
        if(!clients[i].enabled) continue;
        clients[i].xid=(uint32_t)timer_ticks()^read_be32(mac+2)^(0x37520000u+i*65536);
        lease_restart(i,0);
    }
}
static bool lease_send(bool second,struct link_client *c) {
    uint8_t frame[342]={0},*ip=frame+14,*udp=ip+20,*p=udp+8;
    const uint8_t *mac=second?second_mac:local_mac;
    bool unicast=c->phase==LINK_RENEW;
    uint32_t src=c->phase>=LINK_RENEW?link_address(second):0;
    copy_bytes(frame,unicast?c->server_mac:broadcast_mac,6);
    copy_bytes(frame+6,mac,6);write_be16(frame+12,ETH_TYPE_IPV4);
    ip[0]=0x45;ip[8]=64;ip[9]=17;write_be16(ip+2,328);
    write_be32(ip+12,src);write_be32(ip+16,unicast?c->server:UINT32_MAX);
    write_be16(ip+10,checksum_bytes(ip,20,0));
    write_be16(udp,68);write_be16(udp+2,67);write_be16(udp+4,308);
    p[0]=1;p[1]=1;p[2]=6;write_be32(p+4,c->xid);
    if(!src) p[10]=128;
    write_be32(p+12,src);copy_bytes(p+28,mac,6);
    write_be32(p+236,0x63825363);
    p[240]=53;p[241]=1;p[242]=c->phase==LINK_SELECT?DHCP_DISCOVER:DHCP_REQUEST;
    p[243]=61;p[244]=7;p[245]=1;copy_bytes(p+246,mac,6);
    unsigned off=252;
    if(c->phase==LINK_REQUEST) {
        p[off++]=50;p[off++]=4;write_be32(p+off,c->offer);off+=4;
        p[off++]=54;p[off++]=4;write_be32(p+off,c->server);off+=4;
    }
    static const uint8_t request[]={55,6,1,3,6,51,58,59,255};
    copy_bytes(p+off,request,sizeof(request));
    if(second) return net_device_secondary_send && net_device_secondary_send(frame,sizeof(frame));
    return send_ethernet(frame,sizeof(frame));
}
static void lease_poll(void) {
    uint64_t now=timer_ticks();
    for(unsigned i=0;i<2;i++) {
        struct link_client *c=&clients[i];
        if(!c->enabled) continue;
        if(c->phase>=LINK_BOUND) {
            if(now>=c->end) lease_restart(i,now);
            else if(now>=c->t2 && c->phase!=LINK_REBIND) {
                c->phase=LINK_REBIND;c->next=now;c->retries=0;
            } else if(now>=c->t1 && c->phase==LINK_BOUND) {
                c->phase=LINK_RENEW;c->xid++;c->next=now;c->retries=0;
            }
        }
        if(c->phase==LINK_BOUND || now<c->next) continue;
        if(c->phase==LINK_REQUEST && c->retries>=4) lease_restart(i,now);
        bool ok=lease_send(i,c);
        c->next=now+(ok?(100u<<c->retries):10u);
        if(ok && c->retries<5) c->retries++;
    }
}
struct lease_options { uint32_t server,mask,router,dns,life,t1,t2;uint8_t type; };
static bool lease_options(const uint8_t *p,unsigned n,struct lease_options *o) {
    unsigned seen=0;
    for(unsigned i=240;i<n;) {
        unsigned kind=p[i++];
        if(!kind) continue;
        if(kind==255) return o->type && o->server;
        if(i>=n) return false;
        unsigned len=p[i++];
        if(len>n-i) return false;
        unsigned bit=0;
        switch(kind) {
        case 53: if(len!=1) return false;o->type=p[i];bit=1;break;
        case 54: case 1: case 3: case 6: case 51: case 58: case 59: {
            if(len<4 || len%4 || (len!=4 && kind!=3 && kind!=6)) return false;
            uint32_t v=read_be32(p+i);
            switch(kind) {
            case 54:o->server=v;bit=2;break;
            case 1:o->mask=v;bit=4;break;
            case 3:o->router=v;bit=8;break;
            case 6:o->dns=v;bit=16;break;
            case 51:o->life=v;bit=32;break;
            case 58:o->t1=v;bit=64;break;
            case 59:o->t2=v;bit=128;break;
            }
            break;
        }
        }
        if(seen&bit) return false;
        seen|=bit;i+=len;
    }
    return false;
}
static void lease_receive(bool second,const uint8_t *frame,const uint8_t *udp,unsigned n) {
    struct link_client *c=&clients[second];
    const uint8_t *ip=frame+14,*p=udp+8;
    if(n<249 || n!=read_be16(udp+4) || !ip[8] || (frame[6]&1) ||
       (read_be16(udp+6) && udp_checksum(read_be32(ip+12),read_be32(ip+16),udp,n)) ||
       p[0]!=2 || p[1]!=1 || p[2]!=6 || read_be32(p+4)!=c->xid ||
       !mac_equals(p+28,second?second_mac:local_mac) || read_be32(p+236)!=0x63825363) return;
    struct lease_options o={0};
    if(!lease_options(p,n-8,&o) || read_be32(ip+12)!=o.server ||
       (c->phase!=LINK_SELECT && c->phase!=LINK_REBIND && c->server!=o.server)) return;
    uint64_t now=timer_ticks();
    if(o.type==DHCP_NAK && c->phase!=LINK_BOUND && c->phase!=LINK_SELECT) {
        lease_restart(second,now+100);return;
    }
    uint32_t addr=read_be32(p+16);
    if(!addr && c->phase>=LINK_RENEW) addr=link_address(second);
    if(!(addr>>24) || addr>>24==127 || addr>=0xe0000000u) return;
    if(o.type==DHCP_OFFER && c->phase==LINK_SELECT) {
        c->offer=addr;c->server=o.server;c->phase=LINK_REQUEST;c->next=now;c->retries=0;
        return;
    }
    if(o.type!=DHCP_ACK || !o.life || c->phase==LINK_SELECT || c->phase==LINK_BOUND ||
       addr!=c->offer) return;
    if(c->phase>=LINK_RENEW) {
        if(!o.mask) o.mask=link_mask[second];
        if(!o.router) o.router=lease_gateway[second];
        if(!o.dns) o.dns=second?second_dns:read_be32(dhcp_dns_ip_bytes);
    }
    if(!o.mask || (~o.mask&(~o.mask+1)) || !usable_host4(addr,o.mask) ||
       !usable_host4(o.server,o.mask) || ((addr^o.server)&o.mask) || addr==o.server ||
       (o.router && (((addr^o.router)&o.mask) || !usable_host4(o.router,o.mask) || addr==o.router)) ||
       (o.dns && (o.dns>=0xe0000000u || o.dns>>24==127))) return;
    uint32_t dst=read_be32(ip+16);
    if(dst!=UINT32_MAX && dst!=addr) return;
    uint32_t other=link_address(!second);
    if(other && (second || second_mac) && (connected4(!second,addr) || !((addr^other)&o.mask))) return;
    uint64_t life=(uint64_t)o.life*100;
    bool custom=o.t1 && o.t1<o.t2 && o.t2<o.life;
    c->t1=now+(custom?(uint64_t)o.t1*100:life/2);
    c->t2=now+(custom?(uint64_t)o.t2*100:life*7/8);
    c->end=now+life;c->phase=LINK_BOUND;c->server=o.server;
    copy_bytes(c->server_mac,frame+6,6);
    lease_publish(second,addr,o.mask,o.router,o.dns);
}
