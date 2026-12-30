/* Two Ethernet segments with optional PIM source-specific forwarding. Keep
 * listener state separate from this host's own UDP subscriptions and
 * permanent peer IDs. All updates and lookups run in the network worker. */
#define ROUTE_LISTENERS 64
#define ROUTE_SOURCES 16
struct multicast_listener {
    uint64_t until;
    bool v6,second,exclude;
    uint8_t reporter[16],group[16],sources[ROUTE_SOURCES][16];
    unsigned count;
};
static struct multicast_listener downstream[ROUTE_LISTENERS];
static uint64_t next_query[2][2],other_querier[2][2];
static unsigned startup_queries[2][2];
static void pim_reset(void);
static void election(bool v6,bool second,const uint8_t *source,unsigned qrv,unsigned qqi,unsigned response) {
    if(!dynamic_multicast) return;
    const uint8_t *self=v6?interfaces[second].ip6_link:second?second_bytes:local_ip_bytes;
    if(!v6 && (!connected4(second,read_be32(source)) ||
       !usable_host4(read_be32(source),link_mask[second]))) return;
    if(v6 && !ip6_scoped(source)) return;
    unsigned i=0,width=v6?16:4;
    while(i<width && source[i]==self[i]) i++;
    if(i==width || source[i]>self[i]) return;
    uint64_t interval=(uint64_t)(qrv?qrv:2)*(qqi?qqi:125)*100+response/2;
    other_querier[second][v6]=timer_ticks()+interval;
    next_query[second][v6]=0;
    startup_queries[second][v6]=0;
}
static void query_sent(bool second,bool v6,uint64_t now) {
    other_querier[second][v6]=0;
    unsigned *count=&startup_queries[second][v6];
    next_query[second][v6]=now+(*count?12500:3125);
    if(*count<2) (*count)++;
}

static void multicast_router_reset(void) {
    pim_reset();
    clear_bytes((uint8_t *)other_querier,sizeof(other_querier));
    clear_bytes((uint8_t *)startup_queries,sizeof(startup_queries));
    clear_bytes((uint8_t *)downstream,sizeof(downstream));
    clear_bytes((uint8_t *)next_query,sizeof(next_query));
}
static bool route_equal(bool v6,const uint8_t *a,const uint8_t *b) {
    return v6?ip6_equal(a,b):read_be32(a)==read_be32(b);
}
static bool routable_group(bool v6,const uint8_t *g) {
    if(v6) return g[0]==255 && (g[1]&15)==14;
    /* Do not cross the local control block or administrative boundaries. */
    return read_be32(g)>0xe00000ffu && g[0]<239;
}
static unsigned route_source(const struct multicast_listener *r,const uint8_t *src) {
    unsigned i=0;
    while(i<r->count && !route_equal(r->v6,r->sources[i],src)) i++;
    return i;
}
static bool pim_downstream(bool,bool,const uint8_t *,const uint8_t *);
static bool pim_upstream(bool,bool,const uint8_t *);
static bool route_wanted(bool v6,bool second,const uint8_t *group,const uint8_t *src) {
    if(pim_downstream(v6,second,group,src)) return true;
    uint64_t now=timer_ticks();
    for(unsigned i=0;i<ROUTE_LISTENERS;i++) {
        const struct multicast_listener *r=&downstream[i];
        if(r->until>now && r->v6==v6 && r->second==second && route_equal(v6,r->group,group) &&
           (r->exclude!=(route_source(r,src)<r->count))) return true;
    }
    return false;
}
static void route_record(bool v6,bool second,const uint8_t *host,const uint8_t *group,
                         unsigned type,unsigned count) {
    if(!routable_group(v6,group)) return;
    unsigned width=v6?16:4;
    uint64_t now=timer_ticks();
    struct multicast_listener *r=NULL,*free_slot=NULL;
    for(unsigned i=0;i<ROUTE_LISTENERS;i++) {
        struct multicast_listener *p=&downstream[i];
        if(p->until<=now) { free_slot=p;continue; }
        if(p->v6==v6 && p->second==second && route_equal(v6,p->reporter,host) &&
           route_equal(v6,p->group,group)) { r=p;break; }
    }
    if(!r) {
        if(!free_slot || type==6) return;
        r=free_slot;
        r->v6=v6;r->second=second;r->count=0;r->exclude=false;
        copy_bytes(r->reporter,host,width);copy_bytes(r->group,group,width);
    }
    /* MODE_IS / CHANGE_TO replace state. ALLOW and BLOCK are deltas.
     * An over-capacity filter must never broaden forwarding. */
    if(type<=4) { r->count=0;r->exclude=!(type&1); }
    bool add=type<=4 || ((type==5)!=r->exclude);
    for(unsigned i=0;i<count;i++) {
        const uint8_t *src=group+width*(i+1);
        unsigned j=route_source(r,src);
        if(add && j==r->count) {
            if(j==ROUTE_SOURCES) { r->until=0;return; }
            copy_bytes(r->sources[r->count++],src,width);
        } else if(!add && j<r->count) {
            r->count--;
            if(j!=r->count) copy_bytes(r->sources[j],r->sources[r->count],width);
        }
    }
    r->until=(r->exclude || r->count)?now+26000:0;
}
static void route_report(bool v6,bool second,const uint8_t *host,const uint8_t *dst,
                         const uint8_t *msg,unsigned n) {
    if(!dynamic_multicast || !interfaces[1].mac || n<8) return;
    unsigned width=v6?16:4;
    if(v6) {
        if(!ip6_scoped(host) || ip6_equal(host,interfaces[second].ip6_link)) return;
    } else {
        uint32_t src=read_be32(host),self=second?second_address:local_ip;
        if(!connected4(second,src) || src==self || !usable_host4(src,link_mask[second])) return;
    }
    if(msg[0]!=(v6?143:0x22)) {
        bool leave=msg[0]==(v6?132:0x17);
        if(n!=(v6?24:8) || (!leave && msg[0]!=(v6?131:0x16) && (v6 || msg[0]!=0x12))) return;
        const uint8_t *group=msg+n-width;
        static const uint8_t routers[16]={255,2,[15]=2};
        if(leave?(v6?!ip6_equal(dst,routers):read_be32(dst)!=0xe0000002u):
           !route_equal(v6,dst,group)) return;
        route_record(v6,second,host,group,leave?3:2,0);
        return;
    }
    static const uint8_t listeners[16]={255,2,[15]=0x16};
    if(v6?!ip6_equal(dst,listeners):read_be32(dst)!=0xe0000016u) return;
    /* Validate every record and auxiliary length before committing any. */
    for(unsigned pass=0;pass<2;pass++) {
        unsigned off=8;
        for(unsigned i=0;i<read_be16(msg+6);i++) {
            if(n-off<4+width) return;
            const uint8_t *rec=msg+off;
            unsigned count=read_be16(rec+2),size=4+width*(1+count)+4*rec[1];
            if(!rec[0] || rec[0]>6 || size>n-off) return;
            if(pass) route_record(v6,second,host,rec+4,rec[0],count);
            off+=size;
        }
        if(off!=n) return;
    }
}
static void multicast_forward4(const uint8_t *ip,uint16_t n,bool second) {
    uint32_t src=read_be32(ip+12),self=second?second_address:local_ip;
    if(!second_online() || n>1500 || ip[0]!=0x45 || ip[8]<=1 || src==self ||
       (!(usable_host4(src,link_mask[second]) && connected4(second,src)) &&
        !(ip[16]==232 && pim_upstream(false,second,ip+12))) || !routable_group(false,ip+16) ||
       !route_wanted(false,!second,ip+16,ip+12)) return;
    uint8_t frame[1514]={1,0,0x5e};
    copy_bytes(frame+3,ip+17,3);frame[3]&=127;
    copy_bytes(frame+6,second?local_mac:second_mac,6);
    write_be16(frame+12,ETH_TYPE_IPV4);
    copy_bytes(frame+14,ip,n);
    frame[22]--;write_be16(frame+24,0);
    write_be16(frame+24,checksum_bytes(frame+14,20,0));
    (void)transmit4(!second,frame,14+n);
}
#include "net_pim.inc"

/* General queries use QRV 2, QQI 125 seconds, response interval 10 s. */
static void multicast_router_poll(void) {
    if(!dynamic_multicast || !interfaces[1].mac) return;
    uint64_t now=timer_ticks();
    pim_poll(now);
    for(unsigned i=0;i<2;i++) {
        struct ip6_interface *nic=&interfaces[i];
        if(link_address(i) && now>=other_querier[i][0] && now>=next_query[i][0]) {
            uint8_t frame[50]={1,0,0x5e,0,0,1},*ip=frame+14,*msg=ip+24;
            copy_bytes(frame+6,iface_mac(nic),6);write_be16(frame+12,ETH_TYPE_IPV4);
            ip[0]=0x46;write_be16(ip+2,36);ip[8]=1;ip[9]=2;ip[20]=0x94;ip[21]=4;
            write_be32(ip+12,i?second_address:local_ip);write_be32(ip+16,0xe0000001u);
            write_be16(ip+10,checksum_bytes(ip,24,0));
            msg[0]=17;msg[1]=100;msg[8]=2;msg[9]=125;
            write_be16(msg+2,checksum_bytes(msg,12,0));
            if(transmit4(i,frame,sizeof(frame))) query_sent(i,false,now);
        }
        if(nic->link_probe.state==DAD_READY && now>=other_querier[i][1] && now>=next_query[i][1]) {
            uint8_t frame[90]={0x33,0x33,0,0,0,1},*ip=frame+14,*msg=ip+48;
            static const uint8_t alert[8]={58,0,5,2,0,0,1,0};
            copy_bytes(frame+6,iface_mac(nic),6);write_be16(frame+12,0x86dd);
            ip6_header(ip,nic->ip6_link,all_nodes,0,36,1);copy_bytes(ip+40,alert,8);
            msg[0]=130;write_be16(msg+4,10000);msg[24]=2;msg[25]=125;
            write_be16(msg+2,ip6_sum(ip,58,msg,28));
            if(ip6_transmit(nic,frame,sizeof(frame))) query_sent(i,true,now);
        }
    }
}
