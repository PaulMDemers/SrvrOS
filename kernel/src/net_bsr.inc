/* RFC 5059 non-scoped zone. Receive complete sets per prefix, with
 * separate fragment staging so partial updates never change forwarding. */
#define BSR_SLOTS 24
struct rp_record {
    uint8_t group[16],address[16],bits,priority;
    uint64_t until;
};
struct bootstrap {
    uint8_t address[16],priority,mask;
    uint16_t tag;
    bool elected;
    uint64_t expires,next,announce;
    struct rp_record live[BSR_SLOTS],partial[BSR_SLOTS];
};
static struct bootstrap bootstrap[2];
static void bootstrap_reset(void) {
    clear_bytes((uint8_t *)bootstrap,sizeof(bootstrap));
}
static bool bsr_match(const uint8_t *a,const uint8_t *b,unsigned bits) {
    for(unsigned i=0;i<bits;i++) if((a[i/8]^b[i/8])&(128u>>(i%8))) return false;
    return true;
}
static uint32_t bsr_digest(bool v6,const uint8_t *a,unsigned bits) {
    uint32_t value=0;
    for(unsigned i=0;i<(v6?4u:1u) && bits;i++) {
        value^=read_be32(a+4*i)&prefix_mask(bits<32?bits:32);
        bits=bits<32?0:bits-32;
    }
    return value;
}
static const uint8_t *pim_rp(bool v6,const uint8_t *g) {
    if(rp[v6][0] || !pim_sm) return rp[v6];
    struct bootstrap *b=bootstrap+v6;
    uint64_t now=timer_ticks();
    uint32_t base=1103515245u*bsr_digest(v6,g,b->mask)+12345u,score=0;
    const struct rp_record *best=NULL;
    for(unsigned i=0;i<BSR_SLOTS;i++) {
        const struct rp_record *r=&b->live[i];
        if(r->until<=now || !bsr_match(g,r->group,r->bits)) continue;
        uint32_t hash=(1103515245u*(base^bsr_digest(v6,r->address,v6?128:32))+12345u)&0x7fffffff;
        if(!best || r->bits>best->bits || (r->bits==best->bits &&
           (r->priority<best->priority || (r->priority==best->priority &&
            (hash>score || (hash==score && pim_higher(v6,r->address,best->address))))))) {
            best=r;score=hash;
        }
    }
    return best?best->address:unspecified;
}
static const uint8_t *bsr_address(bool v6,unsigned link) {
    if(link>1 || !iface_mac(&interfaces[link])) return NULL;
    if(v6) return ip6_assigned(&interfaces[link])?interfaces[link].ip6_config.address:NULL;
    return link_address(link)?pim_own(false,link):NULL;
}
static bool bsr_prefix(bool v6,const uint8_t *g) {
    return g[0]==(v6?2:1) && !g[1] && !(g[2]&1) && g[3]>=(v6?8:4) &&
           g[3]<=(v6?128:32) && (v6?g[4]==255:(g[4]>>4)==14);
}
static bool bsr_same(const struct rp_record *r,const uint8_t *g) {
    return r->bits==g[3] && bsr_match(r->group,g+4,r->bits);
}
static bool bsr_store(struct rp_record *table,bool v6,const uint8_t *g,const uint8_t *a,
                      unsigned priority,uint64_t until) {
    struct rp_record *slot=NULL;
    uint64_t now=timer_ticks();
    for(unsigned i=0;i<BSR_SLOTS;i++) {
        struct rp_record *r=table+i;
        if(r->until<=now) { if(!slot) slot=r;continue; }
        if(bsr_same(r,g) && route_equal(v6,r->address,a)) { slot=r;break; }
    }
    if(!slot) return false;
    slot->bits=g[3];slot->priority=priority;slot->until=until;
    copy_bytes(slot->group,g+4,v6?16:4);copy_bytes(slot->address,a,v6?16:4);
    return true;
}
static void bsr_input(bool v6,bool link,struct pim_neighbor *from,const uint8_t *m,unsigned n) {
    unsigned w=v6?16:4,af=v6?2:1;
    if(!pim_sm || n<10+w || n>1460 || m[6]>8*w || m[8]!=af || m[9] ||
       !pim_source(v6,m+10) || pim_local(v6,m+10)) return;
    if(pim_peer(v6,link,m+10)!=from && !(v6 && ip6_direct(&interfaces[link],m+10) &&
       ip6_equal(from->address,interfaces[link].ip6_config.router))) return;
    struct bootstrap *b=bootstrap+v6;
    uint64_t now=timer_ticks();
    bool same=route_equal(v6,b->address,m+10);
    if(!same && b->expires>now && (b->priority>m[7] ||
       (b->priority==m[7] && pim_higher(v6,b->address,m+10)))) return;
    for(unsigned pass=0;pass<2;pass++) {
        if(pass) {
            if(!same || b->tag!=read_be16(m+4)) clear_bytes((uint8_t *)b->partial,sizeof(b->partial));
            if(!same) b->announce=0;
            b->tag=read_be16(m+4);b->mask=m[6];b->priority=m[7];b->expires=now+13000;
            b->elected=false;copy_bytes(b->address,m+10,w);
        }
        for(unsigned off=10+w;off<n;) {
            const uint8_t *g=m+off;
            if(n-off<w+8 || !bsr_prefix(v6,g)) return;
            unsigned total=g[w+4],count=g[w+5];off+=w+8;
            if(total>BSR_SLOTS || count>total || n-off<count*(w+6)) return;
            for(unsigned j=0;j<count;j++,off+=w+6) {
                const uint8_t *r=m+off;
                if(r[0]!=af || r[1] || !pim_source(v6,r+2)) return;
                if(pass) bsr_store(b->partial,v6,g,r+2,r[w+4],now+100ull*read_be16(r+w+2));
            }
            if(!pass) continue;
            unsigned found=0,space=0;
            for(unsigned j=0;j<BSR_SLOTS;j++) {
                if(b->partial[j].until>now && bsr_same(&b->partial[j],g)) found++;
                if(b->live[j].until<=now || bsr_same(&b->live[j],g)) space++;
            }
            if((total && found!=total) || space<total) continue;
            for(unsigned j=0;j<BSR_SLOTS;j++) if(bsr_same(&b->live[j],g)) b->live[j].until=0;
            for(unsigned j=0;j<BSR_SLOTS;j++) {
                struct rp_record *r=&b->partial[j];
                if(r->until<=now || !bsr_same(r,g)) continue;
                if(total) bsr_store(b->live,v6,g,r->address,r->priority,r->until);
                r->until=0;
            }
        }
    }
    if(!(m[1]&128) && iface_mac(&interfaces[!link])) {
        uint8_t copy[1460];copy_bytes(copy,m,n);write_be16(copy+2,0);
        (void)pim_send(v6,!link,copy,n);
    }
}
static void bsr_advert(bool v6,const uint8_t *src,const uint8_t *dst,const uint8_t *m,unsigned n) {
    struct bootstrap *b=bootstrap+v6;
    unsigned w=v6?16:4,af=v6?2:1;
    if(!b->elected || !route_equal(v6,dst,b->address) || n<10+w || !m[4] ||
       n!=10+w+m[4]*(4+w) || m[8]!=af || m[9] || !route_equal(v6,m+10,src)) return;
    for(unsigned i=10+w;i<n;i+=4+w) if(!bsr_prefix(v6,m+i)) return;
    for(unsigned i=10+w;i<n;i+=4+w)
        bsr_store(b->live,v6,m+i,src,m[5],timer_ticks()+100ull*read_be16(m+6));
    b->next=0;
}
static void bsr_originate(bool v6,struct bootstrap *b,uint64_t now) {
    unsigned w=v6?16:4,af=v6?2:1,n=10+w;
    uint8_t m[1200]={0x24};
    write_be16(m+4,++b->tag);m[6]=b->mask;m[7]=b->priority;m[8]=af;
    copy_bytes(m+10,b->address,w);
    bool done[BSR_SLOTS]={false};
    for(unsigned i=0;i<BSR_SLOTS;i++) {
        struct rp_record *r=b->live+i;
        if(done[i] || r->until<=now) continue;
        uint8_t *g=m+n;g[0]=af;g[3]=r->bits;copy_bytes(g+4,r->group,w);n+=w+8;
        for(unsigned j=i;j<BSR_SLOTS;j++) {
            r=b->live+j;
            if(r->until<=now || !bsr_same(r,g)) continue;
            done[j]=true;g[w+4]++;g[w+5]++;
            m[n]=af;copy_bytes(m+n+2,r->address,w);
            write_be16(m+n+w+2,(r->until-now+99)/100);m[n+w+4]=r->priority;n+=w+6;
        }
    }
    for(unsigned link=0;link<2;link++) {
        write_be16(m+2,0);
        if(bsr_address(v6,link)) (void)pim_send(v6,link,m,n);
    }
    b->next=now+6000;
}
static void bsr_poll(bool v6,uint64_t now) {
    if(!pim_sm) return;
    struct bootstrap *b=bootstrap+v6;
    const uint8_t *local=bsr_address(v6,bsr_link);
    if(b->elected && (!local || !route_equal(v6,local,b->address))) {
        b->elected=false;b->expires=0;
    }
    if(local && !b->elected && (b->expires<=now || b->priority<64 ||
       (b->priority==64 && pim_higher(v6,local,b->address)))) {
        b->elected=true;b->priority=64;b->mask=v6?126:30;b->expires=UINT64_MAX;
        copy_bytes(b->address,local,v6?16:4);b->next=b->announce=0;
    }
    const uint8_t *candidate=bsr_address(v6,crp_link);
    if(candidate && b->expires>now && now>=b->announce) {
        unsigned w=v6?16:4,af=v6?2:1;
        uint8_t adv[46]={0x28,[4]=1,192,0,150};
        adv[8]=af;copy_bytes(adv+10,candidate,w);
        uint8_t *g=adv+10+w;g[0]=af;g[3]=v6?8:4;g[4]=v6?255:224;
        if(b->elected) bsr_advert(v6,candidate,b->address,adv,14+2*w);
        else {
            struct pim_neighbor *p=pim_peer(v6,crp_link,b->address);
            if(p) (void)pim_unicast(v6,crp_link,b->address,p->mac,adv,14+2*w);
            else return;
        }
        b->announce=now+6000;
    }
    if(b->elected && now>=b->next) bsr_originate(v6,b,now);
}
