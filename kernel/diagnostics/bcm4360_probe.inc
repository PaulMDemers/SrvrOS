/* D11 rev 42 long AC header. Locate PktInfo relative to the independently
 * checked 802.11 boundary, after the four-byte prefix. Offsets are from
 * d11.h d11actxh_pkt, not from the start of the DMA mapping. */
static unsigned link16(const uint8_t *p) { return p[0]|((unsigned)p[1]<<8); }
static void link_tx_header(const uint8_t *frame,bool initial) {
    struct sta_link *l=bus->link;
    const uint8_t *info=frame-124;
    unsigned flags=link16(info+2)&0x41; /* short format or aggregation */
    if(initial) {
        l->probe_spec=link16(info+6);
        l->probe_bytes=link16(info+10);
        l->header_flags=flags<<8;
    } else {
        l->tx_spec=link16(info+6);
        l->tx_bytes=link16(info+10);
        l->header_flags=(l->header_flags&0xff00)|flags;
    }
}

/* One Air7,2 directed probe. STA prepares the complete frame and tunes
 * the radio. Only the polling owner can publish the first descriptor.
 * No callbacks run from the final validation through the reply window. */
static bool probe_request(void) {
    struct sta_probe *p=bus->probe;
    p->check=1;
    const struct sta_hold *h=bus->hold;
    const struct sta_scan *s=bus->scan;
    if(!holding() || h->phase!=2 || !h->verified || h->requests!=1 || h->maps!=1 ||
       h->unmaps || !held_buffer || h->queue!=3 || h->offset!=16 || h->header!=128 ||
       h->kind!=0x40 || h->control!=0xe0000000 || (bus->personal?(h->length<154 || h->length>512):h->length!=269) || h->flags!=h->length ||
       !s->live_peer || !s->policy_verified || s->policy_restored || s->tx_paused ||
       !sta_primary_spec(bus->target_channel) || !s->allowed[bus->target_channel] || !bus->match_rsn ||
       s->station_ready!=3 || result->refused || result->tx_maps!=1)return false;
    p->check=2;
    unsigned base=s->tx_base[3],pa=held_buffer->mapping.pa;
    if(!inside(base,bus->physical,bus->capacity,32) || !inside(pa,bus->physical,bus->capacity,h->length) ||
       held_buffer->mapping.length!=h->length || held_buffer->direction!=1 ||
       empty_tx_heads(bus->scan)!=7)return false;
    p->check=3;
    const volatile uint32_t *desc=(const void *)(bus->pool+(base-bus->physical));
    if(desc[0]!=h->control || desc[1]!=h->flags || desc[2]!=pa || desc[3]!=0x80000000 ||
       desc[4] || desc[5] || desc[6] || desc[7])return false;
    p->check=4;
    const uint8_t *packet=bus->pool+(pa-bus->physical);
    unsigned header=0;
    if(held_kind(packet,h->length,&header)!=0x40 || header!=128)return false;
    const uint8_t *f=packet+header;
    p->check=5;
    if(f[1] || (f[22]&15))return false;
    p->check=6;
    unsigned n=h->length-header;
    for(unsigned pos=24;pos<n;) {
        if(n-pos<2 || f[pos+1]>n-pos-2 || (pos!=24 && !f[pos]))return false;
        pos+=2+f[pos+1];
    }
    if(bus->link)link_tx_header(f,true);
    p->check=7;
    return true;
}

/* On an unconfirmed transfer leave the private allocation reserved.
 * Do not re-enter STA or reclaim any buffer through an abort callback. */
static _Noreturn void abandon_probe(void) {
    refuse(BAD_QUEUE,0x2c4);
    (void)close_receive();
    __builtin_longjmp(escape,1);
}

static bool inspect_span(unsigned first);

static void probe_sample(volatile uint32_t *d) {
    struct sta_probe *p=bus->probe;
    result->rx_after=d[0x230/4];
    if(!reader_count(result->rx_after,&p->after) || p->after<p->before+p->frames ||
       p->after-result->refilled>POSTED || !live_queue(d))abandon_probe();
    result->completed=p->after;
}

static void probe_once(volatile uint32_t *d,void *iface) {
    struct sta_probe *p=bus->probe;
    if(p->gate || p->sent)return;
    p->gate=1;
    if(!probe_request())return;
    unsigned ch[3]={0};
    p->gate=2;
    if(!scan_command(d,iface,SCAN_GET_CHANNEL,ch,sizeof ch))return;
    p->channel=ch[0];p->scan_channel=ch[2];
    if(p->channel!=bus->target_channel || (p->scan_channel && p->scan_channel!=bus->target_channel))return;
    p->gate=3;
    if(!probe_request() || !live_queue(d) || d[MAC_CTL]!=listening_control() ||
       !valid_span(result->initial_base,result->refill_target,result->refilled) ||
       !reader_count(d[0x230/4],&p->before) || p->before-result->refilled>=POSTED)return;
    volatile uint32_t *q=d+0x2c0/4;
    unsigned base=bus->scan->tx_base[3],tail=base+16;
    p->initial=q[1];
    if(p->initial!=(base&0xffff))return;
    p->gate=4;
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    q[1]=tail;
    p->sent=true;
    result->writes++;
    /* Observe an idle reader at the new position, independent of any
     * response. DMA consumption alone is not proof of radio delivery. */
    for(unsigned i=0;i<500;i++) {
        p->polls++;
        if(!bus->delay(100) || bus->read(0x80)!=0x18001000 ||
           (bus->read(4)&0x406)!=0x406)abandon_probe();
        p->producer=q[1];p->reader=q[4];p->fault=q[5]&0xf0000000;
        if(p->fault || q[2]!=base || q[3]!=0x80000000 || q[0]!=bus->scan->tx_control[3] ||
           p->producer!=(tail&0xffff) || (p->reader>>28)>2)abandon_probe();
        if(p->reader==(0x20000000u|p->producer))p->consumed=true;
        if(p->consumed && !live_queue(d))abandon_probe();
        if(i>=249 && p->consumed)break;
        /* Home can finish as soon as the idle TX reader and a verified
         * reply agree. Inspect only newly completed RX slots while the
         * DPC is excluded. Silence keeps the full observation window. */
        if(bus->connect_turn && p->consumed && !(p->polls&7)) {
            probe_sample(d);
            if(p->after==p->before+p->frames)continue;
            __atomic_thread_fence(__ATOMIC_ACQUIRE);
            if(!inspect_span(p->before+p->frames)) { p->gate=5;return; }
            if(p->matching) { p->gate=7;return; }
        }
    }
    if(!p->consumed)abandon_probe();
    p->gate=5;
    probe_sample(d);
    p->gate=6;
}

static bool peer_response(const uint8_t *f,unsigned n) {
    if(n<42 || f[0]!=0x50 || (f[1]&~8u) || (f[22]&15) || (f[34]&19)!=17 ||
       osl_memcmp(f+4,bus->scan->station,6) || osl_memcmp(f+10,bus->join+36,6) ||
       osl_memcmp(f+16,bus->join+36,6))return false;
    bus->probe->addressed++;
    bool ssid=false,rsn=false,ht=false,vht=false;
    unsigned center=0;
    for(unsigned pos=36;pos<n-4;) {
        if(n-4-pos<2 || f[pos+1]>n-4-pos-2)return false;
        unsigned id=f[pos],size=f[pos+1];
        if(!id) {
            if(ssid || size!=bus->target_size || osl_memcmp(f+pos+2,bus->target,size))return false;
            ssid=true;
        } else if(id==48) {
            if(rsn || !bus->match_rsn(f+pos,size+2))return false;
            rsn=true;
        } else if(id==3 || id==61) {
            if(!size || f[pos+2]!=bus->target_channel)return false;
            if(bus->link && id==61) {
                if(ht || size!=22)return false;
                ht=true;
            }
        } else if(bus->link && id==192) {
            if(vht || size!=5)return false;
            vht=true;
            if(f[pos+2]==1 && !f[pos+4])center=f[pos+3];
        }
        pos+=2+size;
    }
    if(ssid && rsn && ht && center) {
        struct sta_link *l=bus->link;
        if(l->probe_center && l->probe_center!=center)l->center_conflict=true;
        l->probe_center=center;
    }
    return ssid && rsn;
}

/* Parse only the descriptors completed between the two reader samples.
 * The span is still mapped. Inspect after fencing or before the first
 * association DPC while these completed slots are owned by the CPU. */
static bool inspect_span(unsigned first) {
    struct sta_probe *p=bus->probe;
    unsigned offset=(result->rx_ctl&0xfe)>>1;
    if(!valid_span(result->initial_base,result->refill_target,result->refilled))return false;
    for(unsigned i=first;i<p->after;i++) {
        unsigned pa=posted_rx[i%POSTED];
        if(!inside(pa,bus->physical,bus->capacity,2048))return false;
        const uint8_t *data=bus->pool+(pa-bus->physical);
        unsigned n=data[0]|((unsigned)data[1]<<8);
        if(!n || n>2048-offset)return false;
        p->frames++;
        for(unsigned prefix=6;prefix<=8;prefix+=2) {
            const uint8_t *f=data+offset+prefix;
            if(n<=prefix || f[0]!=0x50)continue;
            p->candidates++;
            if(!valid_fcs(f,n-prefix))continue;
            p->responses++;
            if(peer_response(f,n-prefix))p->matching++;
            break;
        }
    }
    return true;
}

static void inspect_responses(void) {
    struct sta_probe *p=bus->probe;
    if(inspect_span(p->before+p->frames))p->gate=7;
}
