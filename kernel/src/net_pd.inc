/* One requesting router IA_PD. Keep its timers and server independent
 * from IA_NA. All selected /64s share the downstream link. */
static struct {
    struct dh6_client client;
    uint8_t bits,count;
    struct { uint8_t address[16];struct dad_probe probe; } subnet[PD_SUBNETS];
    uint64_t preferred,advertise;
    bool published,addresses_changed;
    struct { uint8_t address[16],mac[6];uint64_t until; } host[32];
    struct { uint8_t frame[1514];uint16_t size;uint64_t until; } pending[4];
    unsigned cursor;
} pd;
static bool pd_lan(struct ip6_interface *nic) {
    return pd_up<2 && nic==&interfaces[!pd_up];
}
static struct dad_probe *pd_probe(const uint8_t *target) {
    for(unsigned i=0;i<pd.count;i++)
        if(ip6_equal(target,pd.subnet[i].address)) return &pd.subnet[i].probe;
    return NULL;
}
static const uint8_t *pd_router(const uint8_t *address) {
    for(unsigned i=0;i<pd.count;i++) {
        if(pd.subnet[i].probe.state!=DAD_READY) continue;
        unsigned j=0;
        while(j<8 && address[j]==pd.subnet[i].address[j]) j++;
        if(j==8) return pd.subnet[i].address;
    }
    return NULL;
}
static uint32_t pd_seconds(uint64_t until,uint64_t now) {
    return until>now?(uint32_t)((until-now)/1000000):0;
}
static void pd_advertise(struct ip6_interface *lan,uint64_t now,bool withdraw) {
    if(!iface_mac(lan) || lan->link_probe.state!=DAD_READY) return;
    uint8_t ra[24+32*PD_SUBNETS]={134,[4]=64,[16]=1,1};
    uint32_t valid=withdraw?0:pd_seconds(lan->ip6_config.prefix_until,now);
    uint32_t preferred=withdraw?0:pd_seconds(pd.preferred,now);
    if(ip6_valid(interfaces[pd_up].ip6_config.router_until))
        write_be16(ra+6,valid>180?180:valid);
    copy_bytes(ra+18,iface_mac(lan),6);
    unsigned n=24;
    for(unsigned i=0;i<pd.count;i++) {
        if(pd.subnet[i].probe.state!=DAD_READY) continue;
        write_be32(ra+n,0x030440c0);
        write_be32(ra+n+4,valid);write_be32(ra+n+8,preferred);
        copy_bytes(ra+n+16,pd.subnet[i].address,8);
        n+=32;
    }
    if(n>24 && discovery_send(lan,lan->ip6_link,all_nodes,ra,n)) {
        pd.published=!withdraw;
        pd.advertise=now+1000000ull*(valid>=120?60:valid>6?valid/2:3);
    }
}
static void pd_withdraw(uint64_t now) {
    struct ip6_interface *lan=&interfaces[!pd_up];
    if(pd.published) pd_advertise(lan,now,true);
    lan->ip6_config.prefix_until=0;
    lan->prefix_probe.state=DAD_PENDING;
    clear_bytes((uint8_t *)pd.host,sizeof(pd.host));
    clear_bytes((uint8_t *)pd.pending,sizeof(pd.pending));
    pd.addresses_changed=true;
    pd.count=0;pd.published=false;pd.advertise=0;
}
static void pd_poll(struct ip6_interface *nic,uint64_t now,bool drained) {
    if(pd_up>=2 || !interfaces[1].mac) return;
    if(pd_lan(nic)) {
        if(!ip6_valid(nic->ip6_config.prefix_until)) return;
        if(nic->prefix_probe.state==DAD_PENDING) {
            unsigned ready=pd.count;
            bool waiting=false;
            for(unsigned i=0;i<pd.count;i++) {
                struct dad_probe *probe=&pd.subnet[i].probe;
                dad_poll(nic,probe,pd.subnet[i].address,now,drained);
                if(probe->state==DAD_READY && ready==pd.count) ready=i;
                if(probe->state==DAD_PENDING || probe->state==DAD_WAIT) waiting=true;
            }
            if(waiting) return;
            if(ready==pd.count) { nic->prefix_probe.state=DAD_DUPLICATE;return; }
            copy_bytes(nic->ip6_config.address,pd.subnet[ready].address,16);
            nic->prefix_probe.state=DAD_READY;
            pd.addresses_changed=true;
        }
        if(ip6_assigned(nic) && now>=pd.advertise) pd_advertise(nic,now,false);
        return;
    }
    struct dh6_client *c=&pd.client;
    struct ip6_interface *lan=&interfaces[!pd_up];
    if(c->phase==D6_BOUND || c->phase==D6_RENEW || c->phase==D6_REBIND) {
        if(now>=lan->ip6_config.prefix_until || lan->prefix_probe.state==DAD_DUPLICATE) {
            pd_withdraw(now);dh6_begin(c,D6_SOLICIT,now);
        } else if(now>=c->t2 && c->phase!=D6_REBIND) dh6_begin(c,D6_REBIND,now);
        else if(now>=c->t1 && !c->phase) dh6_begin(c,D6_RENEW,now);
    }
    if(!c->phase || now<c->next) return;
    if(c->phase==D6_REQUEST && c->attempts>=10) dh6_begin(c,D6_SOLICIT,now);
    if(!c->attempts && c->xid==dh6[pd_up].xid) c->xid^=0x800000;
    static const uint8_t dst[16]={255,2,[13]=1,0,2},mac[6]={0x33,0x33,0,1,0,2};
    uint8_t udp[256]={2,34,2,35},*m=udp+8;
    write_be32(m,(c->phase<<24)|c->xid);
    write_be32(m+4,0x1000a);write_be32(m+8,0x30001);copy_bytes(m+12,local_mac,6);
    write_be32(m+18,0x80002);
    uint64_t age=(now-c->start)/10000;
    write_be16(m+22,age>65535?65535:age);
    write_be32(m+24,0x60002);write_be16(m+28,82);
    write_be32(m+30,c->phase==D6_SOLICIT?0x19000c:0x190029);
    write_be32(m+34,1+pd_up);
    unsigned n=46;
    if(c->phase!=D6_SOLICIT) {
        write_be32(m+n,0x1a0019);m[n+12]=pd.bits;copy_bytes(m+n+13,c->offer,16);n+=29;
        if(c->phase!=D6_REBIND) {
            write_be32(m+n,0x20000+c->server_len);
            copy_bytes(m+n+4,c->server,c->server_len);n+=4+c->server_len;
        }
    }
    write_be16(udp+4,n+8);
    (void)ip6_emit_from(nic,nic->ip6_link,mac,dst,17,udp,n+8,1);
    unsigned delay=(c->phase==D6_RENEW || c->phase==D6_REBIND?10u:1u)<<c->attempts;
    if(c->attempts<6) c->attempts++;
    c->next=now+1000000ull*(delay>600?600:delay);
}
static bool pd_network(const uint8_t *a,unsigned bits) {
    if(!bits || bits>64 || !ip6_global(a)) return false;
    for(unsigned i=bits;i<128;i++) if(a[i/8]&(128u>>(i%8))) return false;
    return true;
}
static void pd_input(const uint8_t *udp,unsigned n) {
    struct dh6_client *c=&pd.client;
    if(!c->phase || !c->attempts || n<12 || read_be16(udp)!=547 || read_be16(udp+4)!=n ||
       !read_be16(udp+6) || (read_be32(udp+8)&0xffffff)!=c->xid ||
       udp[8]!=(c->phase==D6_SOLICIT?2:7) || !dh6_options_ok(udp+12,n-12)) return;
    const uint8_t *server=NULL,*ia=NULL,*prefix=NULL;
    unsigned size=0;
    bool client=false;
    for(unsigned i=12;i<n;) {
        const uint8_t *v=udp+i+4;
        unsigned type=read_be16(v-4),len=read_be16(v-2);i+=len+4;
        if(type==1) {
            if(client || len!=10 || read_be32(v)!=0x30001 || !mac_equals(v+4,local_mac)) return;
            client=true;
        } else if(type==2) {
            if(server || len<2 || len>sizeof(c->server)) return;
            server=v;size=len;
        } else if(type==25) {
            if(ia || len<12 || read_be32(v)!=1+pd_up || !dh6_options_ok(v+12,len-12)) return;
            ia=v;
            for(unsigned j=12;j<len;) {
                unsigned sz=read_be16(v+j+2);
                if(read_be16(v+j)==26) {
                    if(sz<25 || !dh6_options_ok(v+j+29,sz-25)) return;
                    if(!prefix && pd_network(v+j+13,v[j+12])) prefix=v+j+4;
                }
                j+=sz+4;
            }
        }
    }
    if(!client || !server || !prefix) return;
    if(c->phase!=D6_SOLICIT && c->phase!=D6_REBIND) {
        if(c->server_len!=size) return;
        for(unsigned i=0;i<size;i++) if(c->server[i]!=server[i]) return;
    }
    uint32_t t1=read_be32(ia+4),t2=read_be32(ia+8),preferred=read_be32(prefix),valid=read_be32(prefix+4);
    if(preferred>valid || (t1 && t2 && t1>t2)) return;
    uint64_t now=timer_monotonic_us();
    const uint8_t *a=prefix+9;
    if(!valid) {
        if((c->phase==D6_RENEW || c->phase==D6_REBIND) && pd.bits==prefix[8] && ip6_equal(a,c->offer)) {
            pd_withdraw(now);dh6_begin(c,D6_SOLICIT,now);
        }
        return;
    }
    uint8_t routers[PD_SUBNETS][16];
    unsigned count=0;
    for(unsigned i=0;i<pd_count;i++) {
        if(prefix[8]>48 && pd_ids[i]>=(1u<<(64-prefix[8]))) continue;
        uint8_t *r=routers[count];
        copy_bytes(r,a,16);
        write_be16(r+6,read_be16(a+6)|pd_ids[i]);r[15]=1;
        if(!ip6_direct(&interfaces[pd_up],r)) count++;
    }
    if(!count) return;
    bool changed=pd.count!=count;
    for(unsigned i=0;!changed && i<count;i++)
        if(!ip6_equal(pd.subnet[i].address,routers[i])) changed=true;
    copy_bytes(c->server,server,size);c->server_len=size;
    copy_bytes(c->offer,a,16);pd.bits=prefix[8];
    if(c->phase==D6_SOLICIT) { dh6_begin(c,D6_REQUEST,now);return; }
    struct ip6_interface *lan=&interfaces[!pd_up];
    if(changed || !ip6_valid(lan->ip6_config.prefix_until)) {
        pd_withdraw(now);
        pd.count=count;
        for(unsigned i=0;i<count;i++) {
            copy_bytes(pd.subnet[i].address,routers[i],16);
            pd.subnet[i].probe.state=DAD_PENDING;
        }
    }
    lan->ip6_config.on_link=true;
    lan->ip6_config.prefix_until=now+1000000ull*valid;
    pd.preferred=now+1000000ull*preferred;pd.advertise=0;
    uint64_t base=preferred?preferred:valid;
    c->t1=now+(t1?1000000ull*t1:500000ull*base);
    c->t2=now+(t2?1000000ull*t2:800000ull*base);
    c->phase=D6_BOUND;
}

/* Only forward traffic to and from advertised /64s. Keep learned LAN
 * neighbors separate from the permanent userspace address namespace. */
static void pd_resolved(struct ip6_interface *lan,const uint8_t *target,const uint8_t *mac) {
    if(!pd_lan(lan) || !ip6_direct(lan,target)) return;
    uint64_t now=timer_monotonic_us();
    for(unsigned i=0;i<4;i++) {
        uint8_t *f=pd.pending[i].frame;
        if(pd.pending[i].until<=now || !ip6_equal(f+38,target)) continue;
        pd.pending[i].until=0;
        unsigned slot=pd.cursor++%32;
        copy_bytes(pd.host[slot].address,target,16);copy_bytes(pd.host[slot].mac,mac,6);
        pd.host[slot].until=now+30000000;
        copy_bytes(f,mac,6);copy_bytes(f+6,iface_mac(lan),6);f[21]--;
        (void)ip6_transmit(lan,f,pd.pending[i].size);
    }
}
static void pd_forward(struct ip6_interface *nic,const uint8_t *frame,unsigned n) {
    if(pd_up>=2 || !interfaces[1].mac || !mac_equals(frame,iface_mac(nic))) return;
    struct ip6_interface *lan=&interfaces[!pd_up],*wan=&interfaces[pd_up];
    const uint8_t *ip=frame+14,*src=ip+8,*dst=ip+24;
    if(!ip6_assigned(lan) || !ip6_global(src) || !ip6_global(dst) || ip[7]<2 ||
       pd_probe(src) || pd_probe(dst) ||
       (ip6_assigned(wan) && (ip6_equal(src,wan->ip6_config.address) ||
        ip6_equal(dst,wan->ip6_config.address)))) return;
    const uint8_t *mac=NULL;
    bool outbound=nic==lan;
    if(!ip6_direct(lan,outbound?src:dst) || ip6_direct(lan,outbound?dst:src)) return;
    uint64_t now=timer_monotonic_us();
    unsigned slot=32;
    for(unsigned i=0;i<32;i++)
        if(pd.host[i].until>now && ip6_equal(pd.host[i].address,outbound?src:dst)) { slot=i;break; }
    if(outbound) {
        if(!ip6_valid(wan->ip6_config.router_until)) return;
        if(slot==32) slot=pd.cursor++%32;
        copy_bytes(pd.host[slot].address,src,16);copy_bytes(pd.host[slot].mac,frame+6,6);
        pd.host[slot].until=now+30000000;
        mac=wan->ip6_config.mac;
    } else if(slot<32) mac=pd.host[slot].mac;
    else {
        /* Resolve an inbound-first flow without allocating a permanent
         * socket key. A pending frame expires after one RetransTimer. */
        for(unsigned i=0;i<4;i++) {
            if(pd.pending[i].until>now) continue;
            uint8_t group[16],ns[32]={135,[24]=1,1};
            solicited_node(group,dst);
            copy_bytes(ns+8,dst,16);copy_bytes(ns+26,iface_mac(lan),6);
            if(!discovery_send(lan,pd_router(dst),group,ns,sizeof(ns))) return;
            copy_bytes(pd.pending[i].frame,frame,n+54);
            pd.pending[i].size=n+54;pd.pending[i].until=now+1000000;
            break;
        }
        return;
    }
    struct ip6_interface *out=outbound?wan:lan;
    uint8_t copy[1514];
    copy_bytes(copy,mac,6);copy_bytes(copy+6,iface_mac(out),6);
    copy_bytes(copy+12,frame+12,n+42);copy[21]--;
    (void)ip6_transmit(out,copy,n+54);
}
