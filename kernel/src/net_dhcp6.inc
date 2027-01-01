/* One IA_NA per Ethernet link. DUID-LL is host-wide, IAIDs distinguish
 * interfaces. Only the network worker owns these exchanges. */
enum dh6_phase { D6_BOUND=0,D6_SOLICIT=1,D6_REQUEST=3,D6_RENEW=5,D6_REBIND=6,D6_DECLINE=9 };
struct dh6_client {
    enum dh6_phase phase;
    uint32_t xid;
    uint64_t start,next,t1,t2;
    unsigned attempts,server_len;
    uint8_t server[130],offer[16];
};
static struct dh6_client dh6[2];
static void dh6_begin(struct dh6_client *c,enum dh6_phase phase,uint64_t now) {
    c->phase=phase;c->start=c->next=now;c->attempts=0;
    c->xid=(c->xid*1664525u+1013904223u+(uint32_t)now+read_be32(local_mac+2)+(c==dh6))&0xffffff;
}
static void dh6_reset(struct ip6_interface *nic,uint64_t now) {
    nic->ip6_config.prefix_until=nic->ip6_config.dns_until=0;
    nic->prefix_probe.state=DAD_PENDING;
    dh6_begin(&dh6[nic!=interfaces],D6_SOLICIT,now);
}
static void dh6_poll(struct ip6_interface *nic,uint64_t now) {
    unsigned link=nic!=interfaces;
    struct dh6_client *c=dh6+link;
    if(!auto6[link]) return;
    if(c->phase==D6_BOUND || c->phase==D6_RENEW || c->phase==D6_REBIND) {
        if(now>=nic->ip6_config.prefix_until) dh6_reset(nic,now);
        else if(nic->prefix_probe.state==DAD_DUPLICATE) dh6_begin(c,D6_DECLINE,now);
        else if(now>=c->t2 && c->phase!=D6_REBIND) dh6_begin(c,D6_REBIND,now);
        else if(now>=c->t1 && !c->phase) dh6_begin(c,D6_RENEW,now);
    }
    if(!c->phase || now<c->next) return;
    if(c->phase==D6_REQUEST && c->attempts>=10) dh6_reset(nic,now);
    static const uint8_t dst[16]={255,2,[13]=1,0,2},mac[6]={0x33,0x33,0,1,0,2};
    uint8_t udp[256]={2,34,2,35},*msg=udp+8;
    write_be32(msg,(c->phase<<24)|c->xid);
    write_be32(msg+4,0x1000a);write_be32(msg+8,0x30001);copy_bytes(msg+12,local_mac,6);
    write_be32(msg+18,0x80002);
    uint64_t elapsed=(now-c->start)/10000;
    write_be16(msg+22,elapsed>65535?65535:elapsed);
    write_be32(msg+24,0x60004);write_be16(msg+28,23);write_be16(msg+30,82);
    write_be32(msg+32,c->phase==D6_SOLICIT?0x3000c:0x30028);
    write_be32(msg+36,link+1);
    unsigned n=48;
    if(c->phase!=D6_SOLICIT) {
        write_be32(msg+n,0x50018);copy_bytes(msg+n+4,c->offer,16);n+=28;
        if(c->phase!=D6_REBIND) {
            write_be32(msg+n,0x20000+c->server_len);
            copy_bytes(msg+n+4,c->server,c->server_len);n+=4+c->server_len;
        }
    }
    write_be16(udp+4,n+8);
    bool sent=ip6_emit_from(nic,nic->ip6_link,mac,dst,17,udp,n+8,1);
    if(sent && c->phase==D6_DECLINE) { dh6_reset(nic,now);return; }
    unsigned delay=(c->phase==D6_RENEW || c->phase==D6_REBIND?10u:1u)<<c->attempts;
    if(c->attempts<6) c->attempts++;
    c->next=now+1000000ull*(delay>600?600:delay);
}
static bool dh6_options_ok(const uint8_t *p,unsigned n) {
    while(n) {
        if(n<4) return false;
        unsigned size=read_be16(p+2)+4;
        if(size>n || (read_be16(p)==13 && (size<6 || read_be16(p+4)))) return false;
        n-=size;p+=size;
    }
    return true;
}
static void dh6_input(struct ip6_interface *nic,const uint8_t *udp,unsigned n) {
    unsigned link=nic!=interfaces;
    struct dh6_client *c=dh6+link;
    if(!auto6[link] || !c->phase || !c->attempts || n<12 || read_be16(udp)!=547 ||
       read_be16(udp+4)!=n || !read_be16(udp+6) || (read_be32(udp+8)&0xffffff)!=c->xid ||
       udp[8]!=(c->phase==D6_SOLICIT?2:7) || !dh6_options_ok(udp+12,n-12)) return;
    const uint8_t *server=NULL,*ia=NULL,*addr=NULL,*dns=NULL;
    unsigned server_len=0;
    bool client=false;
    for(unsigned i=12;i<n;) {
        const uint8_t *v=udp+i+4;
        unsigned type=read_be16(v-4),len=read_be16(v-2);i+=len+4;
        if(type==1) {
            if(client || len!=10 || read_be32(v)!=0x30001 || !mac_equals(v+4,local_mac)) return;
            client=true;
        } else if(type==2) {
            if(server || len<2 || len>sizeof(c->server)) return;
            server=v;server_len=len;
        } else if(type==23) {
            if(!len || len%16 || (!ip6_global(v) && !ip6_scoped(v))) return;
            dns=v;
        } else if(type==3) {
            if(ia || len<12 || read_be32(v)!=link+1 || !dh6_options_ok(v+12,len-12)) return;
            ia=v;
            for(unsigned j=12;j<len;) {
                unsigned size=read_be16(v+j+2);
                if(read_be16(v+j)==5 && !addr) {
                    if(size<24 || !dh6_options_ok(v+j+28,size-24)) return;
                    addr=v+j+4;
                }
                j+=size+4;
            }
        }
    }
    if(!server || !client || !ia || !addr || !ip6_global(addr)) return;
    if(c->phase!=D6_SOLICIT && c->phase!=D6_REBIND) {
        if(server_len!=c->server_len) return;
        for(unsigned i=0;i<server_len;i++) if(server[i]!=c->server[i]) return;
    }
    uint32_t t1=read_be32(ia+4),t2=read_be32(ia+8),preferred=read_be32(addr+16),valid=read_be32(addr+20);
    if(preferred>valid || (t1 && t2 && t1>t2)) return;
    uint64_t now=timer_monotonic_us();
    if(!valid) {
        if((c->phase==D6_RENEW || c->phase==D6_REBIND) && ip6_equal(addr,c->offer)) dh6_reset(nic,now);
        return;
    }
    copy_bytes(c->server,server,server_len);c->server_len=server_len;
    copy_bytes(c->offer,addr,16);
    if(c->phase==D6_SOLICIT) { dh6_begin(c,D6_REQUEST,now);return; }
    if(!ip6_equal(nic->ip6_config.address,addr) || !ip6_valid(nic->ip6_config.prefix_until))
        nic->prefix_probe.state=DAD_PENDING;
    copy_bytes(nic->ip6_config.address,addr,16);
    nic->ip6_config.prefix_until=now+1000000ull*valid;
    if(dns) {
        copy_bytes(nic->ip6_config.dns,dns,16);
        nic->ip6_config.dns_until=nic->ip6_config.prefix_until;
    }
    uint64_t base=preferred?preferred:valid;
    c->t1=now+(t1?1000000ull*t1:500000ull*base);
    c->t2=now+(t2?1000000ull*t2:800000ull*base);
    c->phase=D6_BOUND;
}
