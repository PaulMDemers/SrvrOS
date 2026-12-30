/* PIMv2 source-specific mode for two router-to-router links. One
 * adjacency per family on each segment. No RP or wildcard trees. */
#define PIM_TREES 64
static const uint8_t pim_all6[16]={255,2,[15]=13};
static const uint8_t pim_all4[4]={224,0,0,13};
struct pim_neighbor {
    uint8_t address[16];
    uint32_t generation;
    uint64_t until,hello;
};
struct pim_tree {
    bool used,v6,second;
    uint8_t group[16],source[16];
    uint64_t until,refresh;
    bool joined,wanted;
};
static struct pim_neighbor neighbors[2][2];
static struct pim_tree trees[PIM_TREES];
static uint32_t pim_generation;

static void pim_reset(void) {
    pim_generation=(pim_enabled?(uint32_t)timer_monotonic_us():0)^0x53525652u;
    clear_bytes((uint8_t *)neighbors,sizeof(neighbors));
    clear_bytes((uint8_t *)trees,sizeof(trees));
}
static bool pim_group(bool v6,const uint8_t *g) {
    return v6?read_be32(g)==0xff3e0000u:g[0]==232;
}
static struct pim_tree *tree_find(bool v6,bool second,const uint8_t *g,const uint8_t *s,bool create) {
    struct pim_tree *slot=NULL;
    for(unsigned i=0;i<PIM_TREES;i++) {
        struct pim_tree *t=&trees[i];
        if(!t->used) { slot=t;continue; }
        if(t->v6==v6 && t->second==second && route_equal(v6,t->group,g) &&
           route_equal(v6,t->source,s)) return t;
    }
    if(!slot || !create) return NULL;
    *slot=(struct pim_tree){.used=true,.v6=v6,.second=second};
    copy_bytes(slot->group,g,v6?16:4);copy_bytes(slot->source,s,v6?16:4);
    return slot;
}
static bool pim_downstream(bool v6,bool second,const uint8_t *g,const uint8_t *s) {
    if(!pim_enabled || !pim_group(v6,g)) return false;
    struct pim_tree *t=tree_find(v6,second,g,s,false);
    return t && timer_ticks()<t->until && timer_ticks()<neighbors[second][v6].until;
}
static bool pim_upstream(bool v6,bool second,const uint8_t *source) {
    struct pim_neighbor *p=&neighbors[second][v6];
    if(!pim_enabled || timer_ticks()>=p->until) return false;
    if(v6) {
        struct ip6_interface *nic=&interfaces[second];
        return ip6_global(source) && !ip6_direct(nic,source) &&
               ip6_use_secondary(source)==second && ip6_valid(nic->ip6_config.router_until) &&
               ip6_equal(nic->ip6_config.router,p->address);
    }
    uint32_t src=read_be32(source),hop=next_hop4(src);
    return src!=hop && hop==read_be32(p->address) && valid_gateway4(second,hop);
}
static void pim_forget(bool second,bool v6) {
    neighbors[second][v6].until=0;
    for(unsigned i=0;i<PIM_TREES;i++) {
        struct pim_tree *t=&trees[i];
        if(!t->used || t->v6!=v6) continue;
        if(t->second==second) t->until=0;
        else t->joined=false;
    }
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
static bool pim_change(const struct pim_tree *t,bool join) {
    bool v6=t->v6,link=!t->second;
    unsigned w=v6?16:4,af=v6?2:1;
    uint8_t msg[80]={0x23};
    msg[4]=af;copy_bytes(msg+6,neighbors[link][v6].address,w);
    msg[7+w]=1;write_be16(msg+8+w,210);
    uint8_t *g=msg+10+w,*s=g+8+w;
    g[0]=af;g[3]=8*w;copy_bytes(g+4,t->group,w);
    write_be16(g+4+w+(join?0:2),1);
    s[0]=af;s[2]=4;s[3]=8*w;copy_bytes(s+4,t->source,w);
    return pim_send(v6,link,msg,22+3*w);
}
static void pim_input(bool v6,bool link,const uint8_t *src,const uint8_t *msg,unsigned n) {
    if(!pim_enabled || !interfaces[1].mac || n<4 || msg[0]>>4!=2) return;
    const uint8_t *own=v6?interfaces[link].ip6_link:link?second_bytes:local_ip_bytes;
    if(route_equal(v6,src,own) || (v6?!ip6_scoped(src):!valid_gateway4(link,read_be32(src)))) return;
    struct pim_neighbor *p=&neighbors[link][v6];
    uint64_t now=timer_ticks();
    unsigned w=v6?16:4,af=v6?2:1;
    if(msg[0]==0x20) {
        unsigned hold=105,generation=0;
        for(unsigned off=4;off<n;) {
            if(n-off<4) return;
            unsigned type=read_be16(msg+off),len=read_be16(msg+off+2);off+=4;
            if(len>n-off) return;
            if(type==1) { if(len!=2) return;hold=read_be16(msg+off); }
            if(type==20) { if(len!=4) return;generation=read_be32(msg+off); }
            off+=len;
        }
        if(p->until>now && !route_equal(v6,src,p->address)) return;
        if(!hold || now>=p->until || generation!=p->generation) {
            pim_forget(link,v6);
            if(!hold) return;
            p->hello=0;
        }
        p->generation=generation;
        copy_bytes(p->address,src,w);
        p->until=hold==65535?UINT64_MAX:now+hold*100u;
        return;
    }
    if(msg[0]!=0x23 || now>=p->until || !route_equal(v6,src,p->address) ||
       n<10+w || msg[4]!=af || msg[5] || !route_equal(v6,msg+6,own)) return;
    unsigned hold=read_be16(msg+8+w);
    /* Validate all encoded group/source lengths before changing a tree. */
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
                if(s[0]!=af || s[1] || (s[2]&7)!=4 || s[3]!=8*w ||
                   (v6?!ip6_global(s+4):(!s[4] || s[4]==127 || s[4]>=224))) return;
                off+=4+w;
                if(!pass) continue;
                bool join=j<joins && hold;
                struct pim_tree *t=tree_find(v6,link,g+4,s+4,join);
                if(t) t->until=join?(hold==65535?UINT64_MAX:now+100u*hold):0;
            }
        }
        if(off!=n) return;
    }
}
static void pim_poll(uint64_t now) {
    if(!pim_enabled) return;
    for(unsigned link=0;link<2;link++) for(unsigned v6=0;v6<2;v6++) {
        struct pim_neighbor *p=&neighbors[link][v6];
        if(p->until && p->until<=now) pim_forget(link,v6);
        if(p->hello>now || (v6?interfaces[link].link_probe.state!=DAD_READY:!link_address(link))) continue;
        uint8_t hello[18]={0x20,0,0,0,0,1,0,2,0,105,0,20,0,4};
        write_be32(hello+14,read_be32(iface_mac(&interfaces[link])+2)^pim_generation);
        if(pim_send(v6,link,hello,sizeof(hello))) p->hello=now+3000;
    }
    for(unsigned i=0;i<PIM_TREES;i++) trees[i].wanted=trees[i].until>now;
    for(unsigned i=0;i<ROUTE_LISTENERS;i++) {
        const struct multicast_listener *r=&downstream[i];
        if(r->until<=now || r->exclude || !pim_group(r->v6,r->group)) continue;
        for(unsigned j=0;j<r->count;j++) {
            if(!pim_upstream(r->v6,!r->second,r->sources[j])) continue;
            struct pim_tree *t=tree_find(r->v6,r->second,r->group,r->sources[j],true);
            if(t) t->wanted=true;
        }
    }
    for(unsigned i=0;i<PIM_TREES;i++) {
        struct pim_tree *t=&trees[i];
        if(!t->used) continue;
        bool upstream=pim_upstream(t->v6,!t->second,t->source);
        bool join=t->wanted && upstream;
        if((join!=t->joined || (join && now>=t->refresh)) &&
           neighbors[!t->second][t->v6].until>now) {
            if(!pim_change(t,join)) continue;
            t->joined=join;t->refresh=now+6000;
        }
        if(!t->wanted) t->used=false;
    }
}
