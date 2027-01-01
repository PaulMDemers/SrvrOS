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
    /* Raw addresses avoid consuming persistent neighbor slots on queries. */
    unsigned queried;
    uint8_t addresses[GROUP_LIMIT][16];
};
static struct report reports[2*GROUP_LIMIT];
/* Older-version querier timeout: robustness 2, 125 s interval, 10 s response. */
static uint64_t legacy_until[4],igmp1_until[2];

static void report_queue(uint32_t group,uint8_t type,const struct membership *m) {
    if(!worker_started || managed_worker || bounded_connection.started ||
       (group&~SRV_GROUP_ALT4)==0xe0000001u || (SRV_IP6_KEY(group) && ip6_equal(ip6_address(group),all_nodes))) return;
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
    slot->queried=0;slot->due=0;slot->list=*m;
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
static unsigned report_link(uint32_t group) {
    return !SRV_IP6_KEY(group)?((group>>28)==15?3:0):SRV_IP6_SECOND(group)?2:1;
}
static bool report_pending(void) {
    for(unsigned i=0;i<2*GROUP_LIMIT;i++) if(reports[i].remaining) return true;
    return false;
}
/* Max Resp Code is linear below the high bit. Above it, the next three
 * bits encode an exponent and the mantissa has an implicit leading one. */
static unsigned response_time(unsigned code,unsigned bits) {
    unsigned high=1u<<(bits-1),base=high>>3;
    if(code<high) return code;
    return (base|(code&(base-1)))<<(((code/base)&7)+3);
}
static void query_response(uint32_t group,const struct membership *m,unsigned ticks,
                           const uint8_t *sources,unsigned count) {
    bool v6=SRV_IP6_KEY(group);
    if((group&~SRV_GROUP_ALT4)==0xe0000001u || (v6 && ip6_equal(ip6_address(group),all_nodes))) return;
    uint32_t seed=(uint32_t)timer_monotonic_us()^group;
    seed^=seed<<13;seed^=seed>>17;seed^=seed<<5;
    uint64_t due=timer_ticks()+(ticks?seed%ticks:0);
    struct report *slot=NULL;
    for(unsigned i=0;i<2*GROUP_LIMIT;i++) {
        struct report *r=&reports[i];
        if(!r->remaining) { if(!slot) slot=r;continue; }
        if(r->group==group && r->type<3) { slot=r;break; }
    }
    if(!slot) return;
    if(slot->remaining) {
        if(slot->due>due) slot->due=due;
        if(!slot->queried) return;
    } else {
        slot->due=due;slot->queried=0;
    }
    slot->group=group;slot->remaining=1;slot->type=m->any?2:1;
    slot->list=*m;
    if(!count) slot->queried=0;
    for(unsigned i=0;i<count;i++) {
        const uint8_t *src=sources+i*(v6?16:4);
        if(v6?(!ip6_scoped(src) && !ip6_global(src)):(!read_be32(src) || src[0]>=224)) continue;
        if(!m->any) {
            unsigned j=0;
            while(j<m->count && !(v6?ip6_equal(src,ip6_address(m->source[j])):
                                   read_be32(src)==m->source[j])) j++;
            if(j==m->count) continue;
        }
        unsigned j=0;
        while(j<slot->queried && !(v6?ip6_equal(src,slot->addresses[j]):
                                   read_be32(src)==read_be32(slot->addresses[j]))) j++;
        if(j<slot->queried) continue;
        /* Fall back to the full current state if the union does not fit. */
        if(j==GROUP_LIMIT) { slot->queried=0;return; }
        copy_bytes(slot->addresses[slot->queried++],src,v6?16:4);
    }
    if(count && !slot->queried) slot->remaining=0;
}
static void group_query(unsigned link,uint32_t target,unsigned ticks,
                        const uint8_t *sources,unsigned nsrc) {
    uint32_t seen[GROUP_LIMIT];
    unsigned count=0;
    for(unsigned i=0;i<UDP_MAX_SOCKETS;i++) {
        const struct udp_socket *s=&udp_sockets[i];
        if(!s->used || s->link_lost) continue;
        for(unsigned j=0;j<8;j++) {
            uint32_t group=s->groups[j];
            if(!group || report_link(group)!=link || (target && group!=target)) continue;
            unsigned k=0;
            while(k<count && seen[k]!=group) k++;
            if(k<count) continue;
            seen[count++]=group;
            struct membership m={0};
            group_state(group,&m);
            query_response(group,&m,ticks,sources,nsrc);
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
    unsigned link=report_link(r->group);
    struct ip6_interface *nic=link==3?&interfaces[1]:ip6_iface(r->group);
    uint32_t group=v6?r->group:r->group&~SRV_GROUP_ALT4;
    if(!v6 && !link_address(link==3)) return false;
    bool v1=!v6 && timer_ticks()<igmp1_until[link==3];
    bool legacy=v1 || timer_ticks()<legacy_until[link];
    bool leave=false;
    if(legacy) {
        struct membership active={0};
        uint64_t irq=bounded_connection_lock();
        group_state(r->group,&active);
        bounded_connection_unlock(irq);
        leave=!active.any && !active.count;
        if(leave && (v1 || r->type<3)) return true;
    }
    unsigned count=r->queried?r->queried:r->list.count;
    uint16_t n=legacy?(v6?24:8):12+width*(1+count);
    copy_bytes(frame+6,iface_mac(nic),6);
    if(legacy) {
        body[0]=v6?(leave?132:131):v1?0x12:(leave?0x17:0x16);
        report_address(body+(v6?8:4),group,v6);
    } else {
        body[0]=v6?143:0x22;body[7]=1;body[8]=r->queried?1:r->type;
        write_be16(body+10,count);
        report_address(body+12,group,v6);
        for(unsigned i=0;i<count;i++) {
            uint8_t *out=body+12+width*(i+1);
            if(r->queried) copy_bytes(out,r->addresses[i],width);
            else report_address(out,r->list.source[i],v6);
        }
    }
    if(v6) {
        static const uint8_t listeners[16]={0xff,2,[15]=0x16};
        static const uint8_t routers[16]={0xff,2,[15]=2};
        const uint8_t *dst=legacy?(leave?routers:ip6_address(r->group)):listeners;
        static const uint8_t alert[8]={58,0,5,2,0,0,1,0};
        frame[0]=frame[1]=0x33;copy_bytes(frame+2,dst+12,4);
        write_be16(frame+12,0x86dd);
        ip6_header(ip,nic->ip6_link,dst,0,8+n,1);
        copy_bytes(ip+40,alert,8);
        write_be16(body+2,ip6_sum(ip,58,body,n));
    } else {
        uint32_t dst=legacy?(leave?0xe0000002u:group):0xe0000016u;
        frame[0]=1;frame[2]=0x5e;frame[3]=(dst>>16)&127;frame[4]=dst>>8;frame[5]=dst;
        write_be16(frame+12,ETH_TYPE_IPV4);
        ip[0]=0x46;ip[1]=0xc0;write_be16(ip+2,24+n);ip[8]=1;ip[9]=2;
        write_be32(ip+12,link==3?second_address:local_ip);write_be32(ip+16,dst);
        ip[20]=0x94;ip[21]=4;
        write_be16(ip+10,checksum_bytes(ip,24,0));
        write_be16(body+2,checksum_bytes(body,n,0));
    }
    return ip6_transmit(nic,frame,(uint16_t)(body-frame+n));
}
static void multicast_poll(void) {
    uint64_t now=timer_ticks();
    for(unsigned i=0;i<2*GROUP_LIMIT;i++) {
        struct report *r=&reports[i];
        if(!r->remaining || r->due>now) continue;
        uint64_t irq=bounded_connection_lock();
        if(!r->remaining || r->due>now ||
           (SRV_IP6_KEY(r->group) && ip6_iface(r->group)->link_probe.state!=DAD_READY)) {
            bounded_connection_unlock(irq);continue;
        }
        struct report copy=*r;
        r->remaining--;r->due=now+100;
        bounded_connection_unlock(irq);
        (void)send_report(&copy);
    }
}

/* Accept padded Router Alert options and skip unknown skippable TLVs. */
static void mld_query(struct ip6_interface *nic,const uint8_t *ip,uint16_t n) {
    if(n<16 || ip[7]!=1 || !ip6_scoped(ip+8) || ip[40]!=58) return;
    unsigned len=8u*(ip[41]+1);
    if(len+8>n) return;
    bool alert=false;
    const uint8_t *hop=ip+40;
    for(unsigned i=2;i<len;) {
        unsigned type=hop[i++];
        if(!type) continue;
        if(i==len || type>=64) return;
        unsigned size=hop[i++];
        if(size>len-i) return;
        if(type==5) {
            if(alert || size!=2 || read_be16(hop+i)) return;
            alert=true;
        }
        i+=size;
    }
    const uint8_t *msg=hop+len;
    n-=len;
    if(!alert || msg[1] || ip6_sum(ip,58,msg,n)) return;
    if(msg[0]!=130) {
        route_report(true,nic!=interfaces,ip+8,ip+24,msg,n);
        return;
    }
    if((n!=24 && (n<28 || n!=28u+16u*read_be16(msg+26)))) return;
    unsigned link=nic==interfaces?1:2,count=n==24?0:read_be16(msg+26);
    unsigned ms=read_be16(msg+4);
    if(n!=24) ms=response_time(ms,16);
    uint32_t group=0;
    if(ip6_equal(msg+8,unspecified)) {
        if(count || !ip6_equal(ip+24,all_nodes)) return;
        if(n==24) legacy_until[link]=timer_ticks()+26000;
    } else {
        if(!ip6_multicast(msg+8) || !ip6_equal(ip+24,msg+8)) return;
        group=ip6_intern(nic,msg+8,false);
        if(!group) return;
    }
    election(true,nic!=interfaces,ip+8,n==24?2:msg[24]&7,
             n==24?125:response_time(msg[25],8),(ms+9)/10);
    group_query(link,group,(ms+9)/10,count?msg+28:NULL,count);
}
static void igmp_query(const uint8_t *ip,uint16_t header,uint16_t n,bool second) {
    const uint8_t *msg=ip+header;
    if(ip[8]!=1 || n<8 || checksum_bytes(msg,n,0)) return;
    if(msg[0]!=0x11) {
        route_report(false,second,ip+12,ip+16,msg,n);
        return;
    }
    if((n!=8 && (n<12 || n!=12u+4u*read_be16(msg+10)))) return;
    uint32_t group=read_be32(msg+4);
    unsigned count=n==8?0:read_be16(msg+10);
    if((!group && count) || (group && (group>>28)!=14) ||
       read_be32(ip+16)!=(group?group:0xe0000001u)) return;
    unsigned code=n==8?msg[1]:response_time(msg[1],8);
    if(n==8 && !group) {
        if(code) legacy_until[second?3:0]=timer_ticks()+26000;
        else {
            igmp1_until[second]=timer_ticks()+26000;
            code=100; /* IGMPv1 has an implicit ten-second response interval. */
        }
    }
    election(false,second,ip+12,n==8?2:msg[8]&7,n==8?125:response_time(msg[9],8),code*10);
    if(group && second) group|=SRV_GROUP_ALT4;
    group_query(second?3:0,group,code*10,count?msg+12:NULL,count);
}
