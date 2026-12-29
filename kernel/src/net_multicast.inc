/* IGMPv3 / MLDv2 host reports. Track the union of all receivers on this
 * interface. An any-source listener overrides a finite INCLUDE list. */
#define GROUP_LIMIT (8 * UDP_MAX_SOCKETS)
struct membership {
    bool any;
    unsigned count;
    uint32_t source[GROUP_LIMIT];
};
static void group_state(uint32_t group,struct membership *m) {
    m->any=false;m->count=0;
    for(unsigned i=0;i<UDP_MAX_SOCKETS;i++) {
        const struct udp_socket *s=&udp_sockets[i];
        if(!s->used || s->link_lost) continue;
        for(unsigned j=0;j<8;j++) if(s->groups[j]==group) {
            uint32_t src=s->sources[j];
            if(!src) { m->any=true;m->count=0;return; }
            unsigned k=0;
            while(k<m->count && m->source[k]!=src) k++;
            if(k==m->count) m->source[m->count++]=src;
        }
    }
}

/* Defer Ethernet output from descriptor close and setsockopt to net-poll.
 * The worker copies each record before releasing the table lock. */
struct report {
    uint32_t group;
    uint8_t type,remaining;
    uint64_t due;
    struct membership list;
};
static struct report reports[2*GROUP_LIMIT];
/* Older-version querier timeout: robustness 2, 125 s interval, 10 s response. */
static uint64_t legacy_until[2];

static void report_queue(uint32_t group,uint8_t type,const struct membership *m) {
    if(!worker_started || managed_worker || bounded_connection.started ||
       group==0xe0000001u || (SRV_IP6_KEY(group) && ip6_equal(ip6_address(group),all_nodes))) return;
    struct report *slot=NULL;
    for(unsigned i=0;i<2*GROUP_LIMIT;i++) {
        struct report *r=&reports[i];
        if(!r->remaining) { if(!slot) slot=r;continue; }
        if(r->group!=group) continue;
        if(type>=3 && (r->type<3 || type<=4 ||
            (r->type>=5 && m->count && r->list.source[0]==m->source[0]))) {
            r->remaining=0;
            if(!slot) slot=r;
        }
    }
    if(!slot) return;
    slot->group=group;slot->type=type;slot->remaining=type>=3?2:1;
    slot->due=0;slot->list=*m;
    net_request_poll();
}
static void group_change(uint32_t group,uint32_t source,bool join,bool was_any) {
    struct membership current={0};
    group_state(group,&current);
    if(current.any!=was_any) report_queue(group,current.any?4:3,&current);
    else if(source && !current.any) {
        struct membership one={.count=1,.source={source}};
        report_queue(group,join?5:6,&one);
    }
}
static void group_remove(struct udp_socket *s,unsigned i) {
    uint32_t group=s->groups[i],source=s->sources[i];
    s->groups[i]=0;s->sources[i]=0;
    for(unsigned j=0;j<UDP_MAX_SOCKETS;j++)
        for(unsigned k=0;k<8;k++)
            if(udp_sockets[j].used && udp_sockets[j].groups[k]==group &&
               udp_sockets[j].sources[k]==source) return;
    group_change(group,source,false,!source);
}
static void group_query(bool v6,uint32_t target) {
    uint32_t seen[GROUP_LIMIT];
    unsigned count=0;
    for(unsigned i=0;i<UDP_MAX_SOCKETS;i++) {
        const struct udp_socket *s=&udp_sockets[i];
        if(!s->used || s->link_lost) continue;
        for(unsigned j=0;j<8;j++) {
            uint32_t group=s->groups[j];
            if(!group || SRV_IP6_KEY(group)!=v6 || (target && group!=target)) continue;
            unsigned k=0;
            while(k<count && seen[k]!=group) k++;
            if(k<count) continue;
            seen[count++]=group;
            struct membership m={0};
            group_state(group,&m);
            report_queue(group,m.any?2:1,&m);
        }
    }
}
static void report_address(uint8_t *dst,uint32_t id,bool v6) {
    if(v6) copy_bytes(dst,ip6_address(id),16);
    else write_be32(dst,id);
}
static bool send_report(const struct report *r) {
    bool v6=SRV_IP6_KEY(r->group);
    unsigned width=v6?16:4;
    uint8_t frame[1514]={0},*ip=frame+14,*body=ip+(v6?48:24);
    bool legacy=legacy_until[v6] && timer_ticks()<legacy_until[v6];
    bool leave=false;
    if(legacy) {
        struct membership active={0};
        uint64_t irq=bounded_connection_lock();
        group_state(r->group,&active);
        bounded_connection_unlock(irq);
        leave=!active.any && !active.count;
        if(leave && r->type<3) return true;
    }
    uint16_t n=legacy?(v6?24:8):12+width*(1+r->list.count);
    copy_bytes(frame+6,local_mac,6);
    if(legacy) {
        body[0]=v6?(leave?132:131):(leave?0x17:0x16);
        report_address(body+(v6?8:4),r->group,v6);
    } else {
        body[0]=v6?143:0x22;body[7]=1;body[8]=r->type;
        write_be16(body+10,r->list.count);
        report_address(body+12,r->group,v6);
        for(unsigned i=0;i<r->list.count;i++)
            report_address(body+12+width*(i+1),r->list.source[i],v6);
    }
    if(v6) {
        static const uint8_t listeners[16]={0xff,2,[15]=0x16};
        static const uint8_t routers[16]={0xff,2,[15]=2};
        const uint8_t *dst=legacy?(leave?routers:ip6_address(r->group)):listeners;
        static const uint8_t alert[8]={58,0,5,2,0,0,1,0};
        frame[0]=frame[1]=0x33;copy_bytes(frame+2,dst+12,4);
        write_be16(frame+12,0x86dd);
        ip6_header(ip,ip6_link,dst,0,8+n,1);
        copy_bytes(ip+40,alert,8);
        write_be16(body+2,ip6_sum(ip,58,body,n));
    } else {
        uint32_t dst=legacy?(leave?0xe0000002u:r->group):0xe0000016u;
        frame[0]=1;frame[2]=0x5e;frame[3]=(dst>>16)&127;frame[4]=dst>>8;frame[5]=dst;
        write_be16(frame+12,ETH_TYPE_IPV4);
        ip[0]=0x46;ip[1]=0xc0;write_be16(ip+2,24+n);ip[8]=1;ip[9]=2;
        write_be32(ip+12,local_ip);write_be32(ip+16,dst);
        ip[20]=0x94;ip[21]=4;
        write_be16(ip+10,checksum_bytes(ip,24,0));
        write_be16(body+2,checksum_bytes(body,n,0));
    }
    return send_ethernet(frame,(uint16_t)(body-frame+n));
}
static void multicast_poll(void) {
    uint64_t now=timer_ticks();
    for(unsigned i=0;i<2*GROUP_LIMIT;i++) {
        struct report *r=&reports[i];
        if(!r->remaining || r->due>now) continue;
        uint64_t irq=bounded_connection_lock();
        if(!r->remaining || r->due>now ||
           (SRV_IP6_KEY(r->group) && link_probe.state!=DAD_READY)) {
            bounded_connection_unlock(irq);continue;
        }
        struct report copy=*r;
        r->remaining--;r->due=now+100;
        bounded_connection_unlock(irq);
        (void)send_report(&copy);
    }
}

/* Require the router alert, link-local origin, hop limit and checksum
 * before processing an MLD query. Only the fixed eight-byte HBH form. */
static void mld_query(const uint8_t *ip,uint16_t n) {
    const uint8_t *msg=ip+48;
    if(n<32 || ip[7]!=1 || !ip6_scoped(ip+8) || ip[40]!=58 || ip[41] ||
       ip[42]!=5 || ip[43]!=2 || read_be16(ip+44) || msg[0]!=130 || msg[1] ||
       ip6_sum(ip,58,msg,n-8) || (n!=32 && (n<36 || n!=36u+16u*read_be16(msg+26)))) return;
    if(ip6_equal(msg+8,unspecified)) {
        if(!ip6_equal(ip+24,all_nodes)) return;
        if(n==32) legacy_until[1]=timer_ticks()+26000;
        group_query(true,0);
    } else if(msg[8]==255 && ip6_equal(ip+24,msg+8)) {
        uint32_t id=ip6_intern(msg+8,false);
        if(id) group_query(true,id);
    }
}
static void igmp_query(const uint8_t *ip,uint16_t header,uint16_t n) {
    const uint8_t *msg=ip+header;
    if(ip[8]!=1 || n<8 || msg[0]!=0x11 || checksum_bytes(msg,n,0) ||
       (n!=8 && (n<12 || n!=12u+4u*read_be16(msg+10)))) return;
    uint32_t group=read_be32(msg+4);
    if((group && (group>>28)!=14) || read_be32(ip+16)!=(group?group:0xe0000001u)) return;
    if(!group && n==8 && msg[1]) legacy_until[0]=timer_ticks()+26000;
    group_query(false,group);
}
