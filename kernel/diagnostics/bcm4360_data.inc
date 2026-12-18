/* STA has no keys. Reuse its working EAPOL transport to allocate a
 * same-size long D11 header, queue and packet lifetime. The zero body
 * cannot be published. Only the polling owner replaces it, after STA
 * returns, with an independently sealed ToDS MPDU of the same size. */
static bool data_packet_number(const uint8_t *c,uint64_t expected) {
    uint64_t pn=c[0]|(uint64_t)c[1]<<8;
    for(unsigned i=2;i<6;i++)pn|=(uint64_t)c[i+2]<<(8*i);
    return !c[2] && c[3]==0x20 && pn && pn==expected;
}

static bool data_template(const uint8_t *f,unsigned n) {
    static const uint8_t snap[]={0xaa,0xaa,3,0,0,0,0x88,0x8e};
    struct sta_link *l=bus->link;
    struct sta_data *a=&bus->proof->data;
    unsigned h=l->m4_kind==0x88?26:24;
    l->data_kind=f[0];l->data_length=n;l->data_queue=l->queue;l->data_check=1;
    if(!l->active || !l->m4_released || l->peer_exit || l->repeat_m3 ||
       bus->hold->phase!=2 || l->data_tx>=sta_lifetime_limit(bus->personal,STA_LEASE_TX_MAX) || l->data_released!=l->data_tx ||
       l->queue!=l->m4_queue || n!=a->tx_size || n>sizeof a->tx ||
       !sta_data_body(n-h) ||
       f[0]!=l->m4_kind || f[1]!=1 || (f[22]&15))return false;
    l->data_check=2;
    if(osl_memcmp(f+4,bus->join+36,6) || osl_memcmp(f+10,bus->scan->station,6) ||
       osl_memcmp(f+16,bus->join+36,6) || (h==26 && link16(f+24)!=l->m2_tid))return false;
    l->data_check=3;
    if(osl_memcmp(f+h,snap,sizeof snap))return false;
    for(unsigned i=h+8;i<n;i++)if(f[i])return false;
    l->data_check=4;
    const uint8_t *m=a->tx;
    if(m[0]!=f[0] || m[1]!=0x41 || osl_memcmp(m+4,f+4,12) ||
       (h==26 && link16(m+24)!=l->m2_tid) || !data_packet_number(m+h,l->data_tx+1))return false;
    if(osl_memcmp(m+16,a->destination,6))return false;
    if(m[16]&1)for(unsigned i=16;i<22;i++)if(m[i]!=255)return false;
    return true;
}

static bool seal_descriptor(unsigned seq) {
    struct sta_link *l=bus->link;
    struct sta_data *a=&bus->proof->data;
    if(!link_frame(seq) || l->data_check!=4 || l->blocked_stage || l->header_flags)return false;
    for(unsigned i=0;i<MAX_BUFFERS;i++)if(buffers[i].tx_sequence==seq) {
        uint8_t *f=bus->pool+(buffers[i].mapping.pa-bus->physical)+128;
        /* Duration and the non-fragment sequence bits are masked by CCMP.
         * Preserve STA's sequence number and its matching TX status. */
        a->tx[2]=f[2];a->tx[3]=f[3];a->tx[22]=f[22];a->tx[23]=f[23];
        osl_memcpy(f,a->tx,a->tx_size);
        __atomic_thread_fence(__ATOMIC_SEQ_CST);
        if(osl_memcmp(f,a->tx,a->tx_size))return false;
        l->data_sequence=link16(f+22)>>4;
        l->data_check=5;
        return true;
    }
    return false;
}

static void *data_iface;
static bool pump_abandoned;
/* Only the published prefix can retire here. A successor may already
 * be mapped and queued, but it has no hardware producer yet. */
static bool retire_data_prefix(struct sta_link *l) {
    if(l->finished!=l->published || l->freed!=l->published ||
       bus->hold->unmaps!=l->published)return false;
    l->data_released=l->data_tx;
    l->rxba_released=l->rxba_sent;
    l->sync_released=l->sync_sent;
    return true;
}

static bool resume_bar(struct sta_link *l) {
    if(servicing || !l->sync_parked || l->sync_seq!=l->queued || l->queued!=l->published+1 ||
       !data_bar_window(l) || !link_tx_queue(l,l->queued) || held_count()!=1 ||
       l->freed!=l->published || bus->hold->unmaps!=l->published ||
       !tx_producer(l,l->sync_tail,false))return false;
    l->sync_parked=false;
    l->sync_tail=0;
    return true;
}

static bool pump_once(volatile uint32_t *d) {
    struct sta_link *l=bus->link;
    struct sta_data *a=&bus->proof->data;
    if(l->blocked_stage || l->peer_exit || l->repeat_m3 || !l->active ||
       !l->data_mode || !data_iface || result->refused || !live_queue(d))return false;
    l->data_polls++;
    if(a->tx_size && l->data_released==l->data_tx && l->rxba_released==l->rxba_sent &&
       l->sync_mapped==l->sync_released) {
        l->sending=true;
        unsigned rc=0;
        bool ok=guarded_query(d,data_iface,STA_EAPOL,NULL,0,&rc) && !rc &&
            keep_listening(d,d[MAC_CTL],&bus->scan->refreshes,true) && !l->blocked_stage &&
            l->queued==l->published+1 && link_publish(d,data_iface) && !l->blocked_stage;
        l->sending=false;
        if(!ok || l->data_tx!=l->data_released+1)return false;
        a->tx_size=0;
    }
    if(!link_service(d) || l->blocked_stage || l->peer_exit || l->repeat_m3 || result->refused)return false;
    bool retired=retire_data_prefix(l);
    if(l->queued!=l->published) {
        if(!retired || (l->sync_parked && !resume_bar(l)))return false;
        if(!((l->rxba_seq==l->queued && rxba_window(l)) ||
             (l->sync_seq==l->queued && data_bar_window(l))) ||
           !link_publish(d,data_iface) || l->blocked_stage ||
           l->rxba_sent!=l->rxba_mapped || l->sync_sent!=l->sync_mapped)return false;
    }
    return bus->delay(100);
}

/* A guard timeout must unwind the provider callback normally before the
 * outer STA escape. Never jump over the network registry's reference. */
static bool data_pump(void) {
    if(pump_abandoned || escape!=outer_escape || !bus || !bus->link || servicing)return false;
    escape=pump_escape;
    if(__builtin_setjmp(pump_escape)) {
        escape=outer_escape;
        pump_abandoned=true;
        bus->link->data_fault=true;
        return false;
    }
    bool ok=pump_once((volatile void *)bus->regs);
    escape=outer_escape;
    if(!ok)bus->link->data_fault=true;
    return ok;
}

static bool link_data(volatile uint32_t *d,void *iface) {
    struct sta_link *l=bus->link;
    struct sta_proof *p=bus->proof;
    if(data_iface || !iface || !l->active || l->data_mode || !live_queue(d))return false;
    l->data_mode=true;
    p->protected_size=0;
    data_iface=iface;
    pump_abandoned=false;
    p->data.pump=data_pump;
    p->network(&p->data);
    p->data.pump=NULL;
    data_iface=NULL;
    l->data_mode=false;
    if(pump_abandoned)__builtin_longjmp(outer_escape,1);
    return !l->data_fault || (l->blocked_stage && !result->refused && live_queue(d));
}
