/* PIMv2 with static and bootstrap RP mapping, one multicast domain per family.
 * All timers use the network worker's 100 Hz clock. */
#define PIM_TREES 64
#define PIM_PEERS 8
static const uint8_t pim_all6[16]={255,2,[15]=13};
static const uint8_t pim_all4[4]={224,0,0,13};
struct pim_neighbor {
    uint8_t address[16],mac[6];
    uint32_t generation,priority;
    bool priority_present,delay_present;
    uint16_t propagation,override;
    uint8_t secondary[PD_SUBNETS][16],count;
    uint64_t until;
};
struct pim_tree {
    bool used,v6,second,wildcard,wanted;
    uint8_t group[16],source[16];
    uint64_t joins[PIM_PEERS],prunes[PIM_PEERS],refresh;
    uint64_t spt_until,assert_until,register_until,probe,active;
    bool native,loser;
    struct pim_neighbor *upstream,*rpt;
    uint64_t rpt_refresh,prune_pending;
};
static struct pim_neighbor neighbors[2][2][PIM_PEERS];
static struct pim_tree trees[PIM_TREES];
static uint64_t hello_at[2][2];
static uint32_t pim_generation;
static void bootstrap_reset(void);
static const uint8_t *pim_rp(bool v6,const uint8_t *g);
static void pim_reset(void) {
    bootstrap_reset();
    pim_generation=(pim_enabled?(uint32_t)timer_monotonic_us():0)^0x53525652u;
    clear_bytes((uint8_t *)neighbors,sizeof(neighbors));
    clear_bytes((uint8_t *)hello_at,sizeof(hello_at));
    clear_bytes((uint8_t *)trees,sizeof(trees));
}
static bool pim_ssm(bool v6,const uint8_t *g) {
    return v6?read_be32(g)==0xff3e0000u:g[0]==232;
}
static bool pim_asm(bool v6,const uint8_t *g) {
    return pim_sm && routable_group(v6,g) && !pim_ssm(v6,g) && pim_rp(v6,g)[0];
}
static bool pim_group(bool v6,const uint8_t *g) {
    return pim_ssm(v6,g) || pim_asm(v6,g);
}
static const uint8_t *pim_own(bool v6,bool link) {
    return v6?interfaces[link].ip6_link:link?second_bytes:local_ip_bytes;
}
static bool pim_local(bool v6,const uint8_t *a) {
    for(unsigned i=0;i<2;i++) {
        if(v6?ip6_own(&interfaces[i],a):
           link_address(i)==read_be32(a)) return true;
    }
    return false;
}
static bool pim_higher(bool v6,const uint8_t *a,const uint8_t *b) {
    for(unsigned i=0;i<(v6?16u:4u);i++) if(a[i]!=b[i]) return a[i]>b[i];
    return false;
}
static bool pim_dr(bool v6,bool link) {
    uint64_t now=timer_ticks();
    struct pim_neighbor *p=neighbors[link][v6];
    bool priority=true;
    for(unsigned i=0;i<PIM_PEERS;i++)
        if(p[i].until>now && !p[i].priority_present) priority=false;
    for(unsigned i=0;i<PIM_PEERS;i++) {
        if(p[i].until<=now) continue;
        if(priority && p[i].priority!=1) {
            if(p[i].priority>1) return false;
        } else if(pim_higher(v6,p[i].address,pim_own(v6,link))) return false;
    }
    return true;
}
static struct pim_tree *pim_find(bool v6,bool second,const uint8_t *g,const uint8_t *s,bool wild,bool create) {
    struct pim_tree *slot=NULL;
    for(unsigned i=0;i<PIM_TREES;i++) {
        struct pim_tree *t=&trees[i];
        if(!t->used) { slot=t;continue; }
        if(t->v6==v6 && t->second==second && t->wildcard==wild && route_equal(v6,t->group,g) &&
           route_equal(v6,t->source,s)) return t;
    }
    if(!slot || !create) return NULL;
    *slot=(struct pim_tree){.used=true,.v6=v6,.second=second,.wildcard=wild};
    copy_bytes(slot->group,g,v6?16:4);copy_bytes(slot->source,s,v6?16:4);
    return slot;
}
/* LAN Prune Delay defaults apply unless every neighbor advertises the
 * option. With multiple downstream routers preserve forwarding through
 * the override interval even if a peer was suppressing its joins. */
static unsigned pim_delay(bool v6,bool link) {
    unsigned peers=0,propagation=500,override=2500;
    bool capable=true;
    for(unsigned i=0;i<PIM_PEERS;i++) {
        const struct pim_neighbor *p=&neighbors[link][v6][i];
        if(p->until<=timer_ticks()) continue;
        peers++;
        if(!p->delay_present) capable=false;
        if(p->propagation>propagation) propagation=p->propagation;
        if(p->override>override) override=p->override;
    }
    return peers<2?0:capable?(propagation+override+9)/10:300;
}
static bool pim_downstream(bool v6,bool second,const uint8_t *g,const uint8_t *s) {
    if(!pim_enabled || !pim_group(v6,g)) return false;
    struct pim_tree *t=pim_find(v6,second,g,s,false,false);
    struct pim_tree *wild=pim_asm(v6,g)?pim_find(v6,second,g,pim_rp(v6,g),true,false):NULL;
    uint64_t now=timer_ticks();
    if((t && t->prune_pending>now) || (wild && wild->prune_pending>now)) return true;
    for(unsigned i=0;i<PIM_PEERS;i++) {
        if(neighbors[second][v6][i].until<=now) continue;
        if(t && t->joins[i]>now) return true;
        if(wild && wild->joins[i]>now && (!t || t->prunes[i]<=now)) return true;
    }
    return false;
}
static struct pim_neighbor *pim_peer(bool v6,bool link,const uint8_t *target) {
    if(!pim_enabled) return NULL;
    uint8_t hop[4];
    if(v6) {
        struct ip6_interface *nic=&interfaces[link];
        if(!ip6_direct(nic,target)) {
            if(!ip6_global(target) || ip6_use_secondary(target)!=link ||
               !ip6_valid(nic->ip6_config.router_until)) return NULL;
            target=nic->ip6_config.router;
        }
    } else {
        uint32_t gateway=next_hop4(read_be32(target));
        if(!valid_gateway4(link,gateway)) return NULL;
        write_be32(hop,gateway);target=hop;
    }
    for(unsigned i=0;i<PIM_PEERS;i++) {
        struct pim_neighbor *p=&neighbors[link][v6][i];
        if(p->until>timer_ticks() && route_equal(v6,p->address,target)) return p;
    }
    /* A primary always takes precedence over a Hello alias. */
    for(unsigned i=0;i<PIM_PEERS;i++) {
        struct pim_neighbor *p=&neighbors[link][v6][i];
        if(p->until<=timer_ticks()) continue;
        for(unsigned j=0;j<p->count;j++)
            if(route_equal(v6,p->secondary[j],target)) return p;
    }
    return NULL;
}
static bool pim_upstream(bool v6,bool link,const uint8_t *a) {
    return !(v6?ip6_direct(&interfaces[link],a):connected4(link,read_be32(a))) && pim_peer(v6,link,a);
}
static void pim_drop(bool link,bool v6,unsigned index) {
    struct pim_neighbor *p=&neighbors[link][v6][index];
    p->until=0;
    for(unsigned i=0;i<PIM_TREES;i++) {
        struct pim_tree *t=&trees[i];
        if(!t->used || t->v6!=v6) continue;
        if(t->second==link) t->joins[index]=t->prunes[index]=0;
        if(t->upstream==p) t->upstream=NULL;
        if(t->rpt==p) t->rpt=NULL;
    }
}
static void pim_forget(bool link,bool v6) {
    for(unsigned i=0;i<PIM_PEERS;i++) pim_drop(link,v6,i);
    hello_at[link][v6]=0;
}
static bool pim_send(bool v6,bool second,uint8_t *body,unsigned n) {
    struct ip6_interface *nic=&interfaces[second];
    if(v6) {
        static const uint8_t mac[6]={0x33,0x33,0,0,0,13};
        return ip6_emit_from(nic,nic->ip6_link,mac,pim_all6,103,body,n,1);
    }
    static const uint8_t mac[6]={1,0,0x5e,0,0,13};
    write_be16(body+2,checksum_bytes(body,n,0));
    return send_ipv4_packet_from(mac,second?second_bytes:local_ip_bytes,read_be32(pim_all4),103,body,n,1);
}
static bool pim_change(const struct pim_tree *t,const struct pim_neighbor *peer,bool join,bool rpt) {
    /* A PruneEcho names our own downstream address as upstream. */
    bool v6=t->v6,link=peer?!t->second:t->second;
    unsigned w=v6?16:4,af=v6?2:1;
    uint8_t msg[80]={0x23};
    msg[4]=af;copy_bytes(msg+6,peer?peer->address:pim_own(v6,link),w);
    msg[7+w]=1;write_be16(msg+8+w,210);
    uint8_t *g=msg+10+w,*s=g+8+w;
    g[0]=af;g[3]=8*w;copy_bytes(g+4,t->group,w);
    write_be16(g+4+w+(join?0:2),1);
    s[0]=af;s[2]=t->wildcard?7:rpt?5:4;s[3]=8*w;copy_bytes(s+4,t->source,w);
    return pim_send(v6,link,msg,22+3*w);
}
/* Compare preference, metric and finally the highest interface address.
 * Connected paths have preference zero, static/default paths one. */
static uint32_t pim_metric(bool v6,bool link,const uint8_t *s) {
    uint32_t metric=65536;
    unsigned length=0;
    if(!v6) {
        uint32_t a=read_be32(s),hop=next_hop4(a);
        if(connected4(link,a)) return 0;
        for(unsigned i=0;i<count4;i++) {
            struct route4_entry *r=&routes4[i];
            if(r->gateway==hop && (a&r->mask)==r->prefix &&
               (r->mask>length || (r->mask==length && r->metric<metric))) {
                length=r->mask;metric=r->metric;
            }
        }
    } else {
        if(ip6_direct(&interfaces[link],s)) return 0;
        for(unsigned i=0;i<count6;i++) {
            struct route6_entry *r=&routes6[i];
            if(r->link!=link || r->bits<length) continue;
            unsigned bit=0;
            while(bit<r->bits && !((s[bit/8]^r->prefix[bit/8])&(128u>>(bit%8)))) bit++;
            if(bit==r->bits && (bit>length || r->metric<metric)) { length=bit;metric=r->metric; }
        }
    }
    return metric;
}
static void pim_assert(struct pim_tree *t,const uint8_t *sender,const uint8_t *metrics) {
    bool v6=t->v6,link=t->second;
    unsigned w=v6?16:4,af=v6?2:1;
    uint32_t cost=pim_metric(v6,!link,t->source),pref=cost?1:0;
    t->loser=false;
    if(sender) {
        uint32_t other=read_be32(metrics),m=read_be32(metrics+4);
        t->loser=other<pref || (other==pref && (m<cost ||
            (m==cost && pim_higher(v6,sender,pim_own(v6,link)))));
    }
    t->assert_until=timer_ticks()+18000;
    if(t->loser) return;
    uint8_t body[52]={0x25};
    body[4]=body[8+w]=af;body[7]=8*w;
    copy_bytes(body+8,t->group,w);copy_bytes(body+10+w,t->source,w);
    write_be32(body+10+2*w,pref);write_be32(body+14+2*w,cost);
    (void)pim_send(v6,link,body,18+2*w);
}
static bool pim_source(bool v6,const uint8_t *s) {
    return v6?ip6_global(s):s[0] && s[0]!=127 && s[0]<224;
}
static bool pim_unicast(bool,bool,const uint8_t *,const uint8_t *,uint8_t *,unsigned);
#include "net_bsr.inc"

static void pim_receive(bool v6,bool link,const uint8_t *src,const uint8_t *msg,unsigned n,const uint8_t *mac) {
    if(!pim_enabled || !interfaces[1].mac || n<4 || msg[0]>>4!=2) return;
    const uint8_t *own=pim_own(v6,link);
    if(route_equal(v6,src,own) || (v6?!ip6_scoped(src):!valid_gateway4(link,read_be32(src)))) return;
    uint64_t now=timer_ticks();
    unsigned w=v6?16:4,af=v6?2:1,index=PIM_PEERS;
    for(unsigned i=0;i<PIM_PEERS;i++) {
        struct pim_neighbor *q=&neighbors[link][v6][i];
        if(q->until>now && route_equal(v6,src,q->address)) { index=i;break; }
        if(q->until<=now && index==PIM_PEERS) index=i;
    }
    if(index==PIM_PEERS) return;
    struct pim_neighbor *p=&neighbors[link][v6][index];
    if(msg[0]==0x20) {
        unsigned hold=105,generation=0,priority=0;
        bool have_priority=false,delay=false;
        unsigned propagation=0,override=0,count=0;
        uint8_t addresses[PD_SUBNETS][16];
        for(unsigned off=4;off<n;) {
            if(n-off<4) return;
            unsigned type=read_be16(msg+off),len=read_be16(msg+off+2);off+=4;
            if(len>n-off) return;
            if(type==1) { if(len!=2) return;hold=read_be16(msg+off); }
            if(type==2) {
                if(len!=4) return;
                delay=true;propagation=read_be16(msg+off)&0x7fff;override=read_be16(msg+off+2);
            }
            if(type==24) {
                if(len%(w+2)) return;
                for(unsigned i=0;i<len;i+=w+2) {
                    const uint8_t *a=msg+off+i+2;
                    if(a[-2]!=af || a[-1]) return;
                    if(!pim_source(v6,a) || pim_local(v6,a) || route_equal(v6,a,src)) continue;
                    unsigned j=0;
                    while(j<count && !route_equal(v6,addresses[j],a)) j++;
                    if(j==count && count<PD_SUBNETS) copy_bytes(addresses[count++],a,w);
                }
            }
            if(type==19) { if(len!=4) return;priority=read_be32(msg+off);have_priority=true; }
            if(type==20) { if(len!=4) return;generation=read_be32(msg+off); }
            off+=len;
        }
        if(!hold || now>=p->until || generation!=p->generation) {
            pim_drop(link,v6,index);
            if(!hold) return;
            hello_at[link][v6]=0;
        }
        p->delay_present=delay;p->propagation=propagation;p->override=override;
        /* Commit ownership only after validating the entire Hello. */
        p->count=count;
        for(unsigned i=0;i<count;i++) {
            copy_bytes(p->secondary[i],addresses[i],w);
            for(unsigned k=0;k<PIM_PEERS;k++) {
                struct pim_neighbor *old=&neighbors[link][v6][k];
                if(old==p || old->until<=now) continue;
                for(unsigned j=0;j<old->count;j++) if(route_equal(v6,old->secondary[j],addresses[i])) {
                    copy_bytes(old->secondary[j],old->secondary[--old->count],w);
                    break;
                }
            }
        }
        p->generation=generation;p->priority=priority;p->priority_present=have_priority;
        copy_bytes(p->address,src,w);copy_bytes(p->mac,mac,6);
        p->until=hold==65535?UINT64_MAX:now+hold*100u;
        return;
    }
    if(now>=p->until || !route_equal(v6,src,p->address)) return;
    if(msg[0]==0x24) { bsr_input(v6,link,p,msg,n);return; }
    if(msg[0]==0x25 && n==18+2*w && msg[4]==af && !msg[5] && msg[7]==w*8 &&
       msg[8+w]==af && !msg[9+w] && pim_group(v6,msg+8) && pim_source(v6,msg+10+w)) {
        struct pim_tree *t=pim_find(v6,link,msg+8,msg+10+w,false,true);
        if(t && route_wanted(v6,link,t->group,t->source)) pim_assert(t,src,msg+10+2*w);
        return;
    }
    if(msg[0]!=0x23 || n<10+w || msg[4]!=af || msg[5]) return;
    bool addressed=route_equal(v6,msg+6,own);
    unsigned hold=read_be16(msg+8+w);
    for(unsigned pass=0;pass<2;pass++) {
        unsigned off=10+w;
        for(unsigned i=0;i<msg[7+w];i++) {
            if(n-off<8+w) return;
            const uint8_t *g=msg+off;
            if(g[0]!=af || g[1] || g[3]!=8*w || !pim_group(v6,g+4)) return;
            unsigned joins=read_be16(g+4+w),prunes=read_be16(g+6+w);
            off+=8+w;
            for(unsigned j=0;j<joins+prunes;j++) {
                if(n-off<4+w) return;
                const uint8_t *s=msg+off;
                unsigned flags=s[2]&7;
                bool wild=flags==7,rpt=flags==5;
                if(s[0]!=af || s[1] || s[3]!=8*w || !pim_source(v6,s+4) ||
                   (flags!=4 && (!(wild || rpt) || !pim_asm(v6,g+4))) ||
                   (wild && !route_equal(v6,s+4,pim_rp(v6,g+4)))) return;
                off+=4+w;
                if(!pass) continue;
                /* A LAN peer joining our upstream suppresses redundant
                 * refreshes. Override a peer prune while interest remains. */
                if(!addressed) {
                    struct pim_tree *up=pim_find(v6,!link,g+4,s+4,wild,false);
                    if(up && !rpt && up->upstream && route_equal(v6,msg+6,up->upstream->address)) {
                        if(j>=joins || !hold) up->refresh=0;
                        else if(hold>=60 && up->refresh>now && up->refresh<now+6000)
                            up->refresh=now+6000;
                    }
                    continue;
                }
                uint64_t until=!hold?0:hold==65535?UINT64_MAX:now+100u*hold;
                struct pim_tree *t=pim_find(v6,link,g+4,s+4,wild,rpt || j<joins);
                if(!t) continue;
                if(rpt) t->prunes[index]=j<joins?0:until;
                else {
                    if(j<joins && hold) t->prune_pending=0;
                    else if(t->joins[index]>now) {
                        unsigned delay=pim_delay(v6,link);
                        t->prune_pending=delay?now+delay:0;
                    }
                    t->joins[index]=j<joins?until:0;
                }
            }
        }
        if(off!=n) return;
    }
}

static bool pim_unicast(bool v6,bool link,const uint8_t *dst,const uint8_t *mac,uint8_t *msg,unsigned n) {
    if(v6) return ip6_emit(&interfaces[link],mac,dst,103,msg,n,64);
    write_be16(msg+2,checksum_bytes(msg,*msg==0x21?8:n,0));
    return send_ipv4_packet_from(mac,link?second_bytes:local_ip_bytes,read_be32(dst),103,msg,n,64);
}
static void pim_register(struct pim_tree *t,const uint8_t *ip,unsigned n) {
    bool v6=t->v6;
    const uint8_t *target=pim_rp(v6,t->group);
    if(!target[0]) return;
    bool link=v6?ip6_use_secondary(target):ipv4_second(read_be32(target));
    struct pim_neighbor *p=pim_peer(v6,link,target);
    if(n>1452) return;
    uint8_t mac[6];
    if(p) copy_bytes(mac,p->mac,6);
    else if(v6) {
        uint32_t id=ip6_intern(&interfaces[link],target,true);
        if(!id || ip6_route(id,mac,true)) return;
    } else {
        uint32_t hop=next_hop4(read_be32(target));
        if(!valid_gateway4(link,hop)) return;
        if(!arp_cache_lookup(hop,mac)) { (void)send_arp_request(hop);return; }
    }
    uint8_t msg[1460]={0x21};
    uint8_t *inner=msg+8;
    if(ip) copy_bytes(inner,ip,n);
    else {
        msg[4]=0x40;
        if(v6) {
            n=44;
            ip6_header(inner,t->source,t->group,103,4,1);
            inner[40]=0x20;
            write_be16(inner+42,ip6_sum(inner,103,inner+40,4));
        } else {
            n=20;inner[0]=0x45;inner[8]=1;inner[9]=103;write_be16(inner+2,20);
            copy_bytes(inner+12,t->source,4);copy_bytes(inner+16,t->group,4);
            write_be16(inner+10,checksum_bytes(inner,20,0));
        }
    }
    (void)pim_unicast(v6,link,target,mac,msg,8+n);
}
static void pim_copy(bool v6,bool out,const uint8_t *ip,unsigned n) {
    uint8_t frame[1514]={1,0,0x5e};
    if(n>1500 || !iface_mac(&interfaces[out])) return;
    copy_bytes(frame+6,iface_mac(&interfaces[out]),6);
    copy_bytes(frame+14,ip,n);
    if(v6) {
        frame[0]=frame[1]=0x33;copy_bytes(frame+2,ip+36,4);
        write_be16(frame+12,0x86dd);frame[21]--;
        (void)ip6_transmit(&interfaces[out],frame,14+n);
    } else {
        copy_bytes(frame+3,ip+17,3);frame[3]&=127;
        write_be16(frame+12,ETH_TYPE_IPV4);frame[22]--;write_be16(frame+24,0);
        write_be16(frame+24,checksum_bytes(frame+14,20,0));
        (void)transmit4(out,frame,14+n);
    }
}
static void pim_control(bool v6,bool link,const uint8_t *src,const uint8_t *dst,
                        const uint8_t *mac,const uint8_t *msg,unsigned n) {
    if(!pim_sm || n<8 || !pim_source(v6,src) || !pim_local(v6,dst)) return;
    unsigned w=v6?16:4,af=v6?2:1;
    uint64_t now=timer_ticks();
    if(msg[0]==0x28) { bsr_advert(v6,src,dst,msg,n);return; }
    if(msg[0]==0x22 && n==10+2*w && route_equal(v6,pim_rp(v6,msg+8),src) &&
       msg[4]==af && !msg[5] && msg[7]==8*w && msg[8+w]==af && !msg[9+w]) {
        for(unsigned i=0;i<PIM_TREES;i++) {
            struct pim_tree *t=&trees[i];
            if(t->used && t->v6==v6 && t->active>now && route_equal(v6,t->group,msg+8) &&
               (route_equal(v6,t->source,msg+10+w) || route_equal(v6,unspecified,msg+10+w))) {
                t->register_until=now+6000;t->probe=now+5500;
            }
        }
        return;
    }
    unsigned h=v6?40:20;
    if(msg[0]!=0x21 || n<8+h) return;
    const uint8_t *ip=msg+8,*s=ip+(v6?8:12),*g=s+w,*udp=ip+h;
    n-=8;
    if(!pim_asm(v6,g) || !route_equal(v6,pim_rp(v6,g),dst) || !pim_source(v6,s) || pim_local(v6,s)) return;
    if(v6?(ip[0]>>4!=6 || read_be16(ip+4)+40u!=n):
       (ip[0]!=0x45 || read_be16(ip+2)!=n || checksum_bytes(ip,20,0) || (read_be16(ip+6)&0xbfff))) return;
    bool null=(msg[4]&64)!=0;
    unsigned protocol=ip[v6?6:9];
    if(!null && (protocol==103 || (!v6 && protocol==2) ||
       (v6 && (!protocol || protocol==43 || protocol==44 || protocol==60)))) return;
    if(!null && protocol==17 && (n<h+8 || read_be16(udp+4)!=n-h ||
       (v6?(!read_be16(udp+6) || ip6_sum(ip,17,udp,n-h)):
       (read_be16(udp+6) && udp_checksum(read_be32(s),read_be32(g),udp,n-h))))) return;
    bool need=false;
    for(unsigned out=0;out<2;out++) {
        if(!route_wanted(v6,out,g,s)) continue;
        struct pim_tree *t=pim_find(v6,out,g,s,false,true);
        if(!t || (t->native && t->spt_until>now) || (t->loser && t->assert_until>now)) continue;
        t->spt_until=now+21000;need=true;
        if(!null && ip[v6?7:8]>1) pim_copy(v6,out,ip,n);
    }
    if(!need) {
        uint8_t stop[42]={0x22};
        stop[4]=stop[8+w]=af;stop[7]=8*w;
        copy_bytes(stop+8,g,w);copy_bytes(stop+10+w,s,w);
        (void)pim_unicast(v6,link,src,mac,stop,10+2*w);
    }
}
/* Only the source DR encapsulates. A receiver can switch from the RP
 * path once data arrives on the source RPF interface. */
static bool pim_forward(bool v6,bool link,const uint8_t *ip,unsigned n,bool direct) {
    const uint8_t *s=ip+(v6?8:12),*g=ip+(v6?24:16);
    bool asm_group=pim_asm(v6,g);
    bool native=direct || (pim_group(v6,g) && pim_upstream(v6,link,s));
    if(!pim_enabled || !pim_group(v6,g)) return direct && route_wanted(v6,!link,g,s);
    uint64_t now=timer_ticks();
    if(!native && (!asm_group || !pim_peer(v6,link,pim_rp(v6,g)))) {
        if(route_wanted(v6,link,g,s)) {
            struct pim_tree *a=pim_find(v6,link,g,s,false,true);
            if(a && now>=a->assert_until) pim_assert(a,NULL,NULL);
        }
        return false;
    }
    struct pim_tree *t=pim_find(v6,!link,g,s,false,false);
    if(asm_group && direct && !pim_local(v6,pim_rp(v6,g)) && pim_dr(v6,link)) {
        if(!t) t=pim_find(v6,!link,g,s,false,true);
        if(t) {
            t->active=now+21000;
            if(now>=t->register_until) pim_register(t,ip,n);
        }
    }
    if(!route_wanted(v6,!link,g,s) || (t && t->loser && t->assert_until>now)) return false;
    if(asm_group) {
        if(!t) t=pim_find(v6,!link,g,s,false,true);
        if(t) {
            if(!native && t->native && t->spt_until>now) return false;
            t->native=native;t->spt_until=now+21000;
        }
    }
    return true;
}
static void pim_poll(uint64_t now) {
    if(!pim_enabled) return;
    if(pd.addresses_changed && pd_up<2) {
        hello_at[!pd_up][1]=0;
        pd.addresses_changed=false;
    }
    for(unsigned link=0;link<2;link++) for(unsigned v6=0;v6<2;v6++) {
        for(unsigned j=0;j<PIM_PEERS;j++) {
            struct pim_neighbor *p=&neighbors[link][v6][j];
            if(p->until && p->until<=now) pim_drop(link,v6,j);
        }
        if(hello_at[link][v6]>now || (v6?interfaces[link].link_probe.state!=DAD_READY:!link_address(link))) continue;
        uint8_t hello[38+18*PD_SUBNETS]={0x20,0,0,0,0,1,0,2,0,105,0,20,0,4,[19]=19,0,4,0,0,0,1};
        write_be32(hello+14,read_be32(iface_mac(&interfaces[link])+2)^pim_generation);
        write_be32(hello+26,0x20004);write_be16(hello+30,500);write_be16(hello+32,2500);
        unsigned length=34;
        if(v6 && ip6_assigned(&interfaces[link])) {
            bool lan=pd_lan(&interfaces[link]);
            length=38;
            for(unsigned i=0;i<(lan?pd.count:1);i++) {
                if(lan && pd.subnet[i].probe.state!=DAD_READY) continue;
                hello[length]=2;
                copy_bytes(hello+length+2,lan?pd.subnet[i].address:interfaces[link].ip6_config.address,16);
                length+=18;
            }
            write_be32(hello+34,0x180000+length-38);
        }
        if(pim_send(v6,link,hello,length)) hello_at[link][v6]=now+3000;
    }
    bsr_poll(false,now);bsr_poll(true,now);
    for(unsigned i=0;i<PIM_TREES;i++) {
        struct pim_tree *t=&trees[i];
        t->wanted=false;
        if(t->used && t->wildcard && !route_equal(t->v6,t->source,pim_rp(t->v6,t->group))) {
            clear_bytes((uint8_t *)t->joins,sizeof(t->joins));
            continue;
        }
        if(!t->used) continue;
        if(t->prune_pending>now) t->wanted=true;
        for(unsigned j=0;j<PIM_PEERS;j++) if(t->joins[j]>now) t->wanted=true;
        if(t->spt_until>now && route_wanted(t->v6,t->second,t->group,t->source)) t->wanted=true;
        if(t->probe && now>=t->probe) {
            if(t->active>now && now<t->register_until && pim_dr(t->v6,!t->second)) pim_register(t,NULL,0);
            t->probe=0;
        }
    }
    for(unsigned i=0;i<ROUTE_LISTENERS;i++) {
        const struct multicast_listener *r=&downstream[i];
        if(r->until<=now || !pim_group(r->v6,r->group) || !pim_dr(r->v6,r->second)) continue;
        if(r->exclude && !pim_asm(r->v6,r->group)) continue;
        for(unsigned j=0;j<(r->exclude?1:r->count);j++) {
            const uint8_t *target=r->exclude?pim_rp(r->v6,r->group):r->sources[j];
            if(!pim_peer(r->v6,!r->second,target)) continue;
            struct pim_tree *t=pim_find(r->v6,r->second,r->group,target,r->exclude,true);
            if(t) t->wanted=true;
        }
    }
    for(unsigned i=0;i<PIM_TREES;i++) {
        struct pim_tree *t=&trees[i];
        if(!t->used) continue;
        if(t->prune_pending && t->prune_pending<=now) {
            if(!t->wanted && !pim_change(t,NULL,false,false)) continue;
            t->prune_pending=0;
        }
        struct pim_neighbor *p=t->wanted && !pim_local(t->v6,t->source) &&
            (t->wildcard || pim_upstream(t->v6,!t->second,t->source))?
            pim_peer(t->v6,!t->second,t->source):NULL;
        if(t->upstream && t->upstream!=p) {
            if(!pim_change(t,t->upstream,false,false)) continue;
            t->upstream=NULL;
        }
        if(p && (!t->upstream || now>=t->refresh) && pim_change(t,p,true,false)) {
            t->upstream=p;t->refresh=now+6000;
        }
        /* Prune the RP branch only after the native path is live and
         * the two paths have distinct upstream routers. Undo on fallback. */
        struct pim_neighbor *rpt=NULL;
        if(!t->wildcard && pim_asm(t->v6,t->group)) {
            struct pim_tree *wild=pim_find(t->v6,t->second,t->group,pim_rp(t->v6,t->group),true,false);
            if(wild && wild->wanted && wild->upstream && wild->upstream!=p &&
               ((t->native && t->spt_until>now) || !route_wanted(t->v6,t->second,t->group,t->source)))
                rpt=wild->upstream;
        }
        if(t->rpt && t->rpt!=rpt) {
            if(!pim_change(t,t->rpt,true,true)) continue;
            t->rpt=NULL;
        }
        if(rpt && (t->rpt!=rpt || now>=t->rpt_refresh) && pim_change(t,rpt,false,true)) {
            t->rpt=rpt;t->rpt_refresh=now+6000;
        }
        if(!t->rpt && !t->wanted && t->active<=now && t->assert_until<=now) {
            t->used=false;
            for(unsigned j=0;j<PIM_PEERS;j++) if(t->prunes[j]>now) t->used=true;
        }
    }
}
