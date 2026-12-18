/* Pinned wlc_pub.h sends an Ethernet SDU. The bool return is not a
 * completion. The descriptor, hardware and STA release must all agree. */
static int proof_submit(void *iface) {
    struct sta_link *l=bus->link;
    if(!holding() || !servicing || !firing || !l || !l->sending || !bus->proof ||
       l->queued!=l->finished || l->freed!=l->finished || bus->scan->query)return -1;
    bool data=l->data_mode;
    if(data) {
        if(!l->active || !l->m4_released || !bus->proof->data.tx_size ||
           l->data_tx>=sta_lifetime_limit(bus->personal,STA_LEASE_TX_MAX) || l->data_tx!=l->data_released)return -1;
    } else if(l->proof_step==8) {
        if(!l->installed || !l->verified || !l->m2_released || l->m4 ||
           bus->proof->reply_size!=99)return -1;
    } else if(l->proof_step!=3 || l->m2 || bus->proof->reply_size!=99+l->station_bytes ||
              l->station_bytes<20 || bus->proof->reply_size>sizeof bus->proof->reply)return -1;
    unsigned body=data?bus->proof->data.tx_size-(l->m4_kind==0x88?26:24):0;
    if(data && !sta_data_body(body))return -1;
    unsigned n=14+(data?body-8:bus->proof->reply_size);
    struct packet *p=data?data_packet(n+128):osl_pktget(session_os,n+128);
    if(!p || !osl_pktpull(session_os,p,128))return -1;
    uint8_t *f=osl_pktdata(session_os,p);
    osl_memcpy(f,bus->join+36,6);
    osl_memcpy(f+6,bus->scan->station,6);
    f[12]=0x88;f[13]=0x8e;
    if(data)osl_memset(f+14,0,n-14);
    else osl_memcpy(f+14,bus->proof->reply,bus->proof->reply_size);
    osl_pktsetprio(p,7);
    (void)wlc_sendpkt(controller,p,iface);
    return 0;
}

/* Validate both proposals before moving either producer. They may
 * share queue 3. Advance only one descriptor at a time, and validate
 * the data frame again after the first reader has caught up. */
static bool publish_proof(volatile uint32_t *d,void *iface) {
    struct sta_link *l=bus->link;
    if(l->blocked_stage || l->queued==l->published)return true;
    if(l->ba_seq) {
        if(l->queued!=l->ba_seq+1 || l->m2_check!=4 || l->ba_seq!=l->published+1) {
            l->blocked_stage=l->stage;
            return true;
        }
        unsigned data_queue=l->m2_queue;
        l->queue=3;
        if(!link_validate(d,iface,l->ba_seq))return false;
        if(l->blocked_stage)return true;
        unsigned spec=l->tx_spec,bytes=l->tx_bytes;
        l->queue=data_queue;
        if(!link_validate(d,iface,l->queued))return false;
        if(l->blocked_stage)return true;
        if(l->tx_spec!=spec || l->m2_check!=4)return false;
        l->queue=3;
        if(!link_frame(l->ba_seq) || l->tx_spec!=spec || l->tx_bytes!=bytes ||
           l->header_flags || !link_commit(d))return false;
        l->queue=data_queue;
    }
    return link_publish(d,iface);
}

#include "bcm4360_data.inc"

/* Only after verified M3 and a drained TX path can software keys
 * become live. The last EAPOL frame must independently pass the same
 * producer, peer and channel checks. No second ADDBA or BAR here. */
static bool finish_proof(volatile uint32_t *d,void *iface,uint64_t start) {
    struct sta_link *l=bus->link;
    struct sta_proof *p=bus->proof;
    if(l->queued!=l->published || l->finished!=l->published || l->freed!=l->published ||
       bus->hold->unmaps!=l->published || l->blocked_stage || result->refused ||
       !live_queue(d) || d[MAC_CTL]!=listening_control())return false;
    if(bus->now()-start>=2000000 || !p->install())return true;
    l->proof_step=8;
    l->sending=true;
    unsigned rc=0;
    if(!guarded_query(d,iface,STA_EAPOL,NULL,0,&rc) || rc ||
       !keep_listening(d,d[MAC_CTL],&bus->scan->refreshes,true))return false;
    if(!l->blocked_stage && l->queued!=l->published && !link_publish(d,iface))return false;
    l->sending=false;
    if(!l->m4 || l->blocked_stage)return true;

    l->proof_step=9;
    /* A quiet LAN need not send a protected frame during this window.
     * Report that evidence separately from local handshake completion. */
    while(l->m4_polls<4000 && bus->now()-start<2000000) {
        l->m4_polls++;
        if(!link_service(d) || l->blocked_stage || l->queued!=l->published)return false;
        if(!l->m4_released && l->freed==l->published && bus->hold->unmaps==l->published) {
            l->m4_released=true;
            l->proof_step=10;
            l->active=p->activate();
            if(!l->active)break;
            l->proof_step=11;
            if(p->network)return link_data(d,iface);
        }
        if(l->active) {
            if(l->peer_exit || l->repeat_m3)break;
            if(p->protected_size) {
                l->protected_checked++;
                l->protected_valid=p->verify(p->protected_frame,p->protected_size);
                p->protected_size=0;
                if(l->protected_valid || l->protected_checked>=8)break;
            }
        }
        if(!bus->delay(100))return false;
    }
    return true;
}

static bool link_proof(volatile uint32_t *d,void *iface,uint64_t start) {
    struct sta_link *l=bus->link;
    struct sta_proof *p=bus->proof;
    l->stage=8;l->proof_step=1;
    if(l->peer_exit || !l->m1 || !p->size || !p->advance(false))return true;
    l->proof_step=2;
    /* Drain any separate association TX completion first. */
    while(l->freed<l->published && l->m2_polls<200 && bus->now()-start<2000000) {
        l->m2_polls++;
        if(!link_service(d) || !bus->delay(100))return false;
    }
    if(l->peer_exit || l->freed!=l->published || bus->now()-start>=2000000)return true;
    if(!live_queue(d) || d[MAC_CTL]!=listening_control() || l->blocked_stage || result->refused)return false;
    l->proof_step=3;
    l->sending=true;
    unsigned rc=0;
    if(!guarded_query(d,iface,STA_EAPOL,NULL,0,&rc) || rc ||
       !keep_listening(d,d[MAC_CTL],&bus->scan->refreshes,true))return false;
    l->proof_step=4;
    if(!publish_proof(d,iface))return false;
    l->sending=false;
    if(!l->m2 || l->blocked_stage)return true;
    l->proof_step=5;
    while(l->m2_polls<10000 && bus->now()-start<2000000) {
        l->m2_polls++;
        if(!link_service(d))return false;
        /* An accepted ADDBA response can cause STA to queue a BAR in
         * the same interrupt as message 3. Wait for the guard to exit
         * before checking the channel or publishing this control frame. */
        if(l->blocked_stage)return false;
        if(l->queued!=l->published) {
            if(!bar_window(l) || l->bar_seq!=l->queued || !link_publish(d,iface) ||
               l->blocked_stage || l->bar_sent!=1)return false;
        }
        bool drained=l->freed==l->published && bus->hold->unmaps==l->published;
        l->m2_released=drained;
        l->bar_released=l->bar_sent && drained;
        if(drained && (l->peer_exit || l->rx_conflict))break;
        if(drained && p->size) {
            l->proof_step=6;
            l->m3=true;
            l->verified=p->advance(true);
            if(l->verified) {
                l->proof_step=7;
                return finish_proof(d,iface,start);
            }
            break;
        }
        if(!bus->delay(100))return false;
    }
    return true;
}
