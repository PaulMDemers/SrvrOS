/* Private bounded station association. Only the selected Home peer can
 * advance the exchange. The opt-in proof allows one M2 and one M4. */

/* STA 6.30 dot11_addba_resp. The address and FCS checks below run
 * before this parser. Latch the negotiated window, not the peer frame. */
static void proof_ba_reply(struct sta_link *l,const uint8_t *f,unsigned n) {
    if(!bar_window(l) || n<37 || f[24]!=3 || f[25]!=1 || l->ba_accepted)return;
    l->ba_reply=1;
    if(f[26]!=l->ba_body[2])return;
    l->ba_reply=2;
    if(link16(f+27))return;
    unsigned params=link16(f+29),window=params>>6;
    l->ba_reply=3;
    if(!(params&2) || ((params>>2)&15)!=l->ba_tid)return;
    l->ba_reply=4;
    if(!window || window>l->ba_window)return;
    l->ba_accepted=window;
    l->ba_reply=5;
}

/* At RX unmap, identify only directed, FCS-checked, unprotected
 * FromDS frames. The STA can filter EAPOL before Ethernet delivery.
 * The supplicant still checks the full message including its MIC. */
static void proof_rx(const uint8_t *f,unsigned n) {
    static const uint8_t snap[]={0xaa,0xaa,3,0,0,0,0x88,0x8e};
    struct sta_link *l=bus->link;
    struct sta_proof *p=bus->proof;
    if(!p || !l->assoc_reply || l->assoc_status || bus->hold->phase!=2 ||
       n<30 || (f[22]&15) || osl_memcmp(f+10,bus->join+36,6))return;
    if(bus->personal && l->data_mode && f[0]==0x80 && !f[1] && n>=40 &&
       !osl_memcmp(f+16,bus->join+36,6) && valid_fcs(f,n)) {
        if(l->peer_beacons<3)++l->peer_beacons;
        l->last_peer_us=bus->now();
        return;
    }
    bool local=!osl_memcmp(f+4,bus->scan->station,6);
    /* Keep a pre-activation sample separate from the live FIFO. STA can
     * consume several RX descriptors in one callback, including during
     * response TX. Copy before refill and authenticate later in order. */
    if(l->m4 && (l->data_mode || !l->protected_valid) && (local || (f[4]&1)) &&
       (f[0]==8 || f[0]==0x88) && (f[1]&~0x38u)==0x42 && n>=45 &&
       n-4<=sizeof p->protected_frame && valid_fcs(f,n)) {
        l->protected_rx++;
        if(l->data_mode) {
            l->data_rx++;
            if(l->data_pending==STA_DATA_RX) { l->data_drops++;return; }
            struct sta_data *a=&p->data;
            struct sta_ciphertext *c=&a->rx[(a->head+l->data_pending)%STA_DATA_RX];
            c->size=n-4;
            osl_memcpy(c->frame,f,c->size);
            l->data_pending++;
            if(l->data_pending>l->data_peak)l->data_peak=l->data_pending;
        } else if(!p->protected_size) {
            p->protected_size=n-4;
            osl_memcpy(p->protected_frame,f,n-4);
        }
        return;
    }
    if(!local || osl_memcmp(f+16,bus->join+36,6))return;
    if(f[0]==0xa0 || f[0]==0xc0) {
        if(n==30 && !(f[1]&~8u) && valid_fcs(f,n)) {
            if(bus->personal && l->data_mode && l->active)l->link_departed=true;
            else l->peer_exit=f[0];
            l->peer_reason=link16(f+24);
        }
        return;
    }
    unsigned h=f[0]==0x88?26:24;
    if((f[0]!=8 && f[0]!=0x88) || (f[1]&~0x28u)!=2 || (h==26 && (f[24]&0x80)) ||
       n<h+sizeof snap+99+4 || osl_memcmp(f+h,snap,sizeof snap) || !valid_fcs(f,n))return;
    const uint8_t *key=f+h+sizeof snap;
    unsigned bytes=n-h-sizeof snap-4;
    if(bus->valid_m1(key,bytes))l->raw_m1++;
    else proof_m3(key,bytes,true);
}

/* link_rx has already checked the directed action header, peer and FCS.
 * An immediate receive agreement is scoped to this service call only.
 * Do not let another proposal overwrite the token during validation. */
static void rxba_request(struct sta_link *l,const uint8_t *f,unsigned n) {
    if(!l->data_mode || f[24]!=3 || f[25]!=0)return;
    l->rxba_seen++;
    if(!rxba_window(l) || l->rxba_pending || n!=37 || !f[26] || (f[31]&15))return;
    unsigned params=link16(f+27),tid=(params>>2)&15,window=params>>6;
    if(!(params&2) || tid>7 || window>64)return;
    l->rxba_token=f[26];l->rxba_tid=tid;l->rxba_limit=window?window:64;
    l->rxba_valid++;
    l->rxba_pending=true;
}

static void link_rx(const uint8_t *data) {
    struct sta_link *l=bus->link;
    unsigned n=link16(data),offset=(result->rx_ctl&0xfe)>>1;
    if(!l->auth || n>2048-offset)return;
    for(unsigned skip=6;skip<=8;skip+=2) {
        const uint8_t *f=data+offset+skip;
        if(n>=skip+30)proof_rx(f,n-skip);
        if(n<skip+34 || (f[0]!=0xb0 && f[0]!=0x10 && f[0]!=0xd0) || (f[1]&~8u) || (f[22]&15) ||
           osl_memcmp(f+4,bus->scan->station,6) || osl_memcmp(f+10,bus->join+36,6) ||
           osl_memcmp(f+16,bus->join+36,6) || !valid_fcs(f,n-skip))continue;
        if(f[0]==0xd0) {
            proof_ba_reply(l,f,n-skip);
            rxba_request(l,f,n-skip);
        }
        else if(f[0]==0xb0 && !link16(f+24) && link16(f+26)==2) {
            l->auth_status=link16(f+28);
            if(!l->auth_status)l->auth_reply++;
        } else if(f[0]==0x10 && l->auth_reply && l->assoc) {
            l->assoc_status=link16(f+26);
            unsigned aid=link16(f+28)&0x3fff;
            if(!l->assoc_status && aid && aid<=2007 && (f[24]&19)==17)l->assoc_reply++;
        }
        return;
    }
}

/* The pinned 6.30 STA proto/802.11.h defines an eleven-byte brcm_ie.
 * Accept only its v2 layout after an open-system request. The remaining
 * five bytes are capability fields, never another variable-length IE. */
static unsigned link_auth_format(const uint8_t *f,unsigned n,unsigned *check) {
    *check=1;
    if(n<30 || link16(f+24) || link16(f+26)!=1 || link16(f+28))return 0;
    if(n==30) { *check=5;return 1; }
    *check=2;
    if(n!=41 || f[30]!=221 || f[31]!=9)return 0;
    *check=3;
    if(f[32] || f[33]!=0x10 || f[34]!=0x18)return 0;
    *check=4;
    if(f[35]!=2)return 0;
    *check=5;
    return 2;
}

static bool link_elements(const uint8_t *f,unsigned n,bool assoc) {
    bool name=false,rsn=false;
    for(unsigned pos=assoc?28:24;pos<n;) {
        if(n-pos<2 || f[pos+1]>n-pos-2)return false;
        unsigned size=f[pos+1];
        if(!f[pos]) {
            if(name || size!=bus->target_size || osl_memcmp(f+pos+2,bus->target,size))return false;
            name=true;
        } else if(f[pos]==48) {
            if(!assoc || rsn || !bus->station_rsn || !bus->station_rsn(f+pos,size+2))return false;
            /* Keep the actual station IE stable across descriptor
             * rechecks and retries. The AP's advertisement is distinct. */
            if(bus->proof) {
                struct sta_link *l=bus->link;
                unsigned bytes=size+2;
                if(bytes>sizeof bus->proof->station_ie)return false;
                if(l->station_bytes && (l->station_bytes!=bytes ||
                   osl_memcmp(bus->proof->station_ie,f+pos,bytes)))return false;
                osl_memcpy(bus->proof->station_ie,f+pos,bytes);
                l->station_bytes=bytes;
            }
            rsn=true;
        } else if(f[pos]==221 && size>=4 && !f[pos+2] && f[pos+3]==0x50 &&
                  f[pos+4]==0xf2 && f[pos+5]==1)return false;
        pos+=2+size;
    }
    return name && rsn==assoc;
}

/* STA 6.30 proto/802.11.h distinguishes leaving the ESS (deauth)
 * from leaving the BSS (disassociation). Only our confirmed peer may
 * receive a single departure during the explicit disconnect call. */
enum { STA_DEAUTH_LEAVING=3, STA_DISASSOC_LEAVING=8 };

/* STA 6.30 dot11_addba_req. One immediate Block Ack request may
 * precede a matching QoS M2. Its presence alone cannot publish TX. */
static bool proof_addba(const uint8_t *f,unsigned n,unsigned seq) {
    struct sta_link *l=bus->link;
    l->ba_check=1;
    if(!bus->proof || !l->sending || !l->associated || l->ba_sent || l->m2 ||
       bus->hold->phase!=2 || l->queue!=3 || seq!=l->published+1 ||
       n!=33 || f[0]!=0xd0 || f[1] || (f[22]&15))return false;
    l->ba_check=2;
    if(osl_memcmp(f+4,bus->join+36,6) || osl_memcmp(f+10,bus->scan->station,6) ||
       osl_memcmp(f+16,bus->join+36,6))return false;
    l->ba_check=3;
    if(f[24]!=3 || f[25])return false;
    /* Report only which check failed. Never print the action body. */
    unsigned params=link16(f+27),tid=(params>>2)&15,window=params>>6;
    if(!f[26]) { l->ba_check=5;return false; }
    if(!(params&2)) { l->ba_check=6;return false; }
    if(tid>7) { l->ba_check=7;return false; }
    if(!window || window>64) { l->ba_check=8;return false; }
    if(f[31]&15) { l->ba_check=9;return false; }
    l->ba_check=10;
    if(l->ba_seq) {
        if(l->ba_seq!=seq || osl_memcmp(l->ba_body,f+24,sizeof l->ba_body))return false;
    } else {
        if(!firing || l->proof_step!=3)return false;
        l->ba_seq=seq;l->ba_tid=tid;l->ba_window=window;
        osl_memcpy(l->ba_body,f+24,sizeof l->ba_body);
    }
    l->ba_check=4;
    return true;
}

/* Validate a held response again after STA returns and on both sides
 * of the live channel query. Never publish solely on the packet size. */
static bool rxba_response(const uint8_t *f,unsigned n,unsigned seq) {
    struct sta_link *l=bus->link;
    bool first=l->rxba_check==0;
    l->rxba_check=1;
    if(!rxba_window(l) || l->queue!=sta_tid_queue(l->rxba_tid) || l->rxba_seq!=seq || seq!=l->published+1 ||
       l->rxba_mapped!=l->rxba_sent+1 || n!=33 || f[0]!=0xd0 || f[1] || (f[22]&15))return false;
    l->rxba_check=2;
    if(osl_memcmp(f+4,bus->join+36,6) || osl_memcmp(f+10,bus->scan->station,6) ||
       osl_memcmp(f+16,bus->join+36,6))return false;
    l->rxba_check=3;
    if(f[24]!=3 || f[25]!=1 || f[26]!=l->rxba_token)return false;
    l->rxba_check=4;
    unsigned params=link16(f+29);
    l->rxba_status=link16(f+27);l->rxba_window=params>>6;
    if(!(params&2) || ((params>>2)&15)!=l->rxba_tid || l->rxba_status ||
       !l->rxba_window || l->rxba_window>l->rxba_limit)return false;
    l->rxba_check=5;
    if(first) {
        if(!servicing || firing || !l->rxba_pending)return false;
        osl_memcpy(l->rxba_reply,f+24,sizeof l->rxba_reply);
    } else if(osl_memcmp(l->rxba_reply,f+24,sizeof l->rxba_reply))return false;
    l->rxba_check=6;
    return true;
}

static bool data_template(const uint8_t *f,unsigned n);
static bool seal_descriptor(unsigned seq);

/* Only M2 and M4 may leave as plaintext. Data proposals must also
 * pass the protected replacement check immediately before commit. */
static bool proof_frame(const uint8_t *f,unsigned n) {
    static const uint8_t snap[]={0xaa,0xaa,3,0,0,0,0x88,0x8e};
    struct sta_link *l=bus->link;
    unsigned h=f[0]==0x88?26:24;
    if(l->data_mode)return data_template(f,n);
    bool fourth=l->proof_step==8;
    unsigned *check=fourth?&l->m4_check:&l->m2_check;
    if(fourth) {
        l->m4_length=n;l->m4_kind=f[0];l->m4_queue=l->queue;
    } else {
        l->m2_length=n;l->m2_kind=f[0];l->m2_queue=l->queue;
    }
    *check=1;
    if(!bus->proof || !l->sending || !l->associated || bus->hold->phase!=2 ||
       (fourth?(!l->installed || !l->verified || !l->m2_released || l->m4 ||
                l->m2_queue!=l->queue || l->m2_kind!=f[0]):(l->m2 || (l->proof_step!=3 && l->proof_step!=4))) ||
       (f[0]!=8 && f[0]!=0x88) || f[1]!=1 || (f[22]&15) ||
       bus->proof->reply_size>sizeof bus->proof->reply ||
       bus->proof->reply_size!=(fourth?99:99+l->station_bytes) || n!=h+sizeof snap+bus->proof->reply_size)return false;
    *check=2;
    if(osl_memcmp(f+4,bus->join+36,6) || osl_memcmp(f+10,bus->scan->station,6) ||
       osl_memcmp(f+16,bus->join+36,6) || (h==26 && ((f[24]&0xf8) || f[25])))return false;
    unsigned tid=h==26?f[24]:0;
    if(fourth && tid!=l->m2_tid)return false;
    if(!fourth)l->m2_tid=tid;
    if(l->ba_seq && (h!=26 || tid!=l->ba_tid))return false;
    *check=3;
    if(osl_memcmp(f+h,snap,sizeof snap) ||
       osl_memcmp(f+h+sizeof snap,bus->proof->reply,bus->proof->reply_size))return false;
    *check=4;
    return true;
}

/* The 16-byte control header has no BSSID or management sequence
 * field. Never read those offsets from a 20-byte Block Ack Request. */
static bool proof_bar(const uint8_t *f,unsigned seq) {
    struct sta_link *l=bus->link;
    l->bar_check=1;
    if(!bar_window(l) || l->queue!=3 || seq!=l->ba_seq+2 ||
       f[0]!=0x84 || (f[1]&~8u))return false;
    l->bar_check=2;
    if(osl_memcmp(f+4,bus->join+36,6) || osl_memcmp(f+10,bus->scan->station,6))return false;
    l->bar_check=3;
    /* Single TID, compressed bitmap, normal acknowledgment policy. */
    if(link16(f+16)!=((l->ba_tid<<12)|4) || (f[18]&15))return false;
    l->bar_check=4;
    if(l->ba_reply!=5 || !l->ba_accepted)return false;
    unsigned advance=((link16(f+18)>>4)-(link16(l->ba_body+7)>>4))&4095;
    l->bar_check=5;
    if(advance>=l->ba_accepted || (l->bar_seq && (l->bar_seq!=seq || l->bar_advance!=advance)))return false;
    l->bar_seq=seq;l->bar_advance=advance;l->bar_check=6;
    return true;
}

/* Sequence numbers wrap every 4096 frames, independently of CCMP
 * packet numbers and DMA slots. Accept the next SSN or one in the
 * preceding negotiated window. Pin the offset across channel reads. */
static bool data_bar(const uint8_t *f,unsigned seq) {
    struct sta_link *l=bus->link;
    bool first=!l->sync_check;
    l->sync_check=1;
    if(!data_bar_window(l) || l->sync_seq!=seq || seq!=l->published+1 ||
       l->sync_mapped!=l->sync_sent+1 || l->queue!=sta_tid_queue(l->ba_tid) ||
       l->sync_fifo!=l->queue || l->sync_kind!=0x84 || f[0]!=0x84 || (f[1]&~8u))return false;
    l->sync_check=2;
    if(osl_memcmp(f+4,bus->join+36,6) || osl_memcmp(f+10,bus->scan->station,6))return false;
    l->sync_check=3;
    if(link16(f+16)!=((l->ba_tid<<12)|4) || (f[18]&15))return false;
    l->sync_check=4;
    unsigned lag=(l->data_sequence+1-(link16(f+18)>>4))&4095;
    if(first) {
        if(!servicing || firing)return false;
        l->sync_lag=lag;
    }
    l->sync_check=5;
    if(lag!=l->sync_lag || lag>l->ba_accepted)return false;
    l->sync_check=6;
    return true;
}

/* Re-read the next descriptor after the guarded callback returns. The
 * pinned rev 42 STA uses a 128-byte D11 header on this management queue. */
/* An inbound setup response uses the requested traffic priority.
 * The management queue remains mandatory for all other unsolicited
 * proposals. Recheck the binding both before and after channel reads. */
static bool link_tx_queue(const struct sta_link *l,unsigned seq) {
    if(l->queue>=4)return false;
    if(l->sending)return true;
    if(l->data_mode && l->sync_seq==seq)
        return data_bar_window(l) && l->sync_fifo==l->queue && l->queue==sta_tid_queue(l->ba_tid);
    if(l->data_mode && l->rxba_seq==seq)
        return rxba_window(l) && l->rxba_fifo==l->queue && l->queue==sta_tid_queue(l->rxba_tid);
    return l->queue==3;
}

static struct buffer *link_buffer(unsigned seq) {
    for(unsigned i=0;i<MAX_BUFFERS;i++)if(buffers[i].tx_sequence==seq)return &buffers[i];
    return NULL;
}

static bool link_frame(unsigned seq) {
    struct sta_link *l=bus->link;
    const struct sta_scan *s=bus->scan;
    if(!link_tx_queue(l,seq))return false;
    /* A second descriptor can occupy the otherwise empty sentinel
     * only on a shared queue. It must pass its own full check, including
     * the empty slot following it, before either producer moves. */
    bool pair=l->sending && l->ba_seq==l->published+1 && l->queued==l->published+2;
    bool first=pair && seq==l->ba_seq;
    bool adjacent=pair && (first?l->m2_queue:l->queue)==3;
    unsigned slot=tx_slot(l,l->queue,adjacent && !first);
    bool end=slot+1==l->tx_slots[l->queue];
    unsigned base=s->tx_base[l->queue],room=(slot+(end?1:2))*16;
    l->check=1;
    if(!holding() || l->blocked_stage || l->published>=sta_lifetime_limit(bus->personal,STA_LINK_MAX) || l->published!=l->finished ||
       seq<=l->published || seq>l->queued || l->queued!=l->published+1+pair ||
       l->queued!=bus->hold->maps || bus->hold->requests!=l->queued || result->refused ||
       !s->policy_verified || s->policy_restored || !s->live_peer || !bus->probe->matching ||
       s->tx_paused || s->tx_min_bytes<room || !inside(base,bus->physical,bus->capacity,room))return false;
    l->check=2;
    struct buffer *b=link_buffer(seq);
    bool sync=l->data_mode && !l->sending && seq==l->sync_seq;
    bool bar=sync || bar_window(l);
    if(!b || b->direction!=1 || !b->pkt || b->pkt->next ||
       (bar?b->mapping.length!=STA_BAR_BYTES:b->mapping.length<152) ||
       b->mapping.length>2048 || !inside(b->mapping.pa,bus->physical,bus->capacity,b->mapping.length))return false;
    l->length=b->mapping.length;
    const volatile uint32_t *desc=(const void *)(bus->pool+(base-bus->physical)+slot*16);
    l->check=3;
    const volatile uint32_t *next=end?desc-4*slot:desc+4;
    if(desc[0]!=(end?0xf0000000u:0xe0000000u) || desc[1]!=l->length || desc[2]!=b->mapping.pa ||
       desc[3]!=0x80000000 ||
       (!(first && adjacent) && (next[0] || next[1] || next[2] || next[3])))return false;
    l->check=4;
    l->header=128;
    const uint8_t *f=bus->pool+(b->mapping.pa-bus->physical)+l->header;
    unsigned n=l->length-l->header;
    l->kind=f[0];
    link_tx_header(f,false);
    if(bar) {
        l->check=5;
        return sync?data_bar(f,seq):proof_bar(f,seq);
    }
    if(l->data_mode && !l->sending && seq==l->rxba_seq) {
        l->check=5;
        return rxba_response(f,n,seq);
    }
    if(l->sending) {
        l->check=5;
        if(l->ba_seq==seq || f[0]==0xd0)return proof_addba(f,n,seq);
        return proof_frame(f,n);
    }
    if((f[1]&~8u) || (f[22]&15) || osl_memcmp(f+10,s->station,6))return false;
    bool addressed=!osl_memcmp(f+4,bus->join+36,6),bssid=!osl_memcmp(f+16,bus->join+36,6);
    bool peer=addressed && bssid;
    l->check=5;
    if(bus->hold->phase==3) {
        l->leave_peer=addressed|(bssid<<1);
        l->leave_reason=n==26 && (f[0]==0xa0 || f[0]==0xc0)?link16(f+24):0;
        return peer && l->associated && l->stage==6 && !l->leave &&
            ((f[0]==0xa0 && l->leave_reason==STA_DISASSOC_LEAVING) ||
             (f[0]==0xc0 && l->leave_reason==STA_DEAUTH_LEAVING));
    }
    if(bus->hold->phase!=2 || l->associated)return false;
    if(f[0]==0x40) {
        const uint8_t broadcast[6]={255,255,255,255,255,255};
        return !l->auth && l->probes<5 && (peer || (!osl_memcmp(f+4,broadcast,6) &&
            !osl_memcmp(f+16,broadcast,6))) && link_elements(f,n,false);
    }
    if(!peer)return false;
    if(f[0]==0xb0) {
        if(l->assoc || l->auth>=3)return false;
        l->auth_format=link_auth_format(f,n,&l->auth_check);
        return l->auth_format!=0;
    }
    return !f[0] && l->auth_reply && !l->auth_status && l->assoc<3 && n>=28 &&
        (f[24]&19)==17 && link_elements(f,n,true);
}

/* STA owns descriptor construction. Discover the queue length only
 * from an exact full-address return to base and a matching end marker.
 * The count is monotone even when the hardware position wraps. */
static bool tx_producer(struct sta_link *l,unsigned value,bool second) {
    unsigned q=l->queue,base=bus->scan->tx_base[q],slots=l->tx_slots[q];
    unsigned advance=1+(second && q==3);
    if(!slots && value==base) {
        unsigned count=l->done[q]+1;
        if(second || !l->data_mode || count<256 || count>MAX_SLOTS || (count&(count-1)) ||
           count*16>bus->scan->tx_min_bytes || !inside(base,bus->physical,bus->capacity,count*16))return false;
        const volatile uint32_t *last=(const void *)(bus->pool+(base-bus->physical)+(count-1)*16);
        if(last[0]!=0xf0000000u)return false;
        slots=count;
    }
    unsigned count=l->done[q]+advance;
    unsigned next=slots?count%slots:count;
    if(value!=base+next*16)return false;
    if(slots) {
        /* Only one new proposal may exist. The following descriptor
         * belongs to a completed lap. Clear it while the producer is
         * held and require a blank sentinel on every later validation. */
        if(second || l->freed!=l->published || l->finished!=l->published ||
           bus->hold->unmaps!=l->published || held_count()!=1 ||
           slots*16>bus->scan->tx_min_bytes || !inside(base,bus->physical,bus->capacity,slots*16))return false;
        l->tx_slots[q]=slots;
        volatile uint32_t *sentinel=(void *)(bus->pool+(base-bus->physical)+next*16);
        for(unsigned i=0;i<4;i++)sentinel[i]=0;
        __atomic_thread_fence(__ATOMIC_SEQ_CST);
    }
    return true;
}

/* A nested TX completion can still own its packet. Capture the new
 * request without touching even the following slot of a reused ring.
 * The pump must retire the predecessor and run the full producer,
 * descriptor and channel checks after service returns. */
static bool park_bar(struct sta_link *l,unsigned value) {
    struct buffer *b=link_buffer(l->queued);
    if(!servicing || firing || l->sync_parked || l->freed+1!=l->published ||
       bus->hold->unmaps<l->freed || bus->hold->unmaps>l->published ||
       bus->hold->maps!=l->queued || bus->hold->requests!=l->queued ||
       !b || !b->pkt || b->pkt->next || b->direction!=1 || b->mapping.length!=STA_BAR_BYTES ||
       !inside(b->mapping.pa,bus->physical,bus->capacity,STA_BAR_BYTES))return false;
    l->sync_parked=true;
    l->sync_tail=value;
    l->sync_deferred++;
    l->check=5;
    return data_bar(bus->pool+(b->mapping.pa-bus->physical)+128,l->queued);
}

static bool link_queue(unsigned off,unsigned width,unsigned value) {
    struct sta_link *l=bus->link;
    l->check=0;
    bool second=awaiting_proof_data(l);
    if(width!=4 || off<0x204 || off>0x2c4 || (off-0x204)%64 ||
       (!second && l->queued!=l->published) || l->queued>=sta_lifetime_limit(bus->personal,STA_LINK_MAX))return false;
    l->queue=(off-0x204)/64;
    if(l->data_mode && !l->sending && l->sync_seq==l->queued+1)l->sync_fifo=l->queue;
    if(l->data_mode && !l->sending && l->rxba_seq==l->queued+1)l->rxba_fifo=l->queue;
    if(!link_tx_queue(l,l->queued+1) || !live_queue((void *)bus->regs))return false;
    bool park=l->data_mode && !l->sending && l->sync_seq==l->queued+1 && l->freed!=l->published;
    if(!park && !tx_producer(l,value,second))return false;
    l->queued++;
    if(park?park_bar(l,value):link_frame(l->queued))return true;
    /* A rejected frame on an intact, idle queue can stay held while
     * STA cancels. A queue or mapping failure still ends service now. */
    if(l->check!=5 || (bus->hold->phase!=2 && bus->hold->phase!=3))return false;
    l->blocked_stage=l->stage;
    return true;
}

/* Decode STA 6.30 control sidebands, including the band and center.
 * A center frequency alone never proves the primary channel. */
static unsigned air_center80(unsigned primary) {
    if(primary>=36 && primary<=48)return 42;
    if(primary>=149 && primary<=161)return 155;
    return 0;
}

unsigned sta_channel_width(unsigned primary,unsigned spec) {
    unsigned narrow=sta_primary_spec(primary);
    if(!narrow || spec>0xffff)return 0;
    if(spec==narrow)return 20;
    unsigned center=spec&255,side=(spec>>8)&7;
    if((spec&0xf800)==((narrow&0xc000)|0x1800) && side<2 &&
       center+4*side==primary+2) {
        if(primary<=11)return center>=3 && center<=9?40:0;
        return center==38 || center==46 || center==151 || center==159?40:0;
    }
    if((spec&0xf800)==0xe000 && side<4 && center && center==air_center80(primary) &&
       center+4*side==primary+6)return 80;
    return 0;
}

unsigned sta_home_width(unsigned spec) { return sta_channel_width(161,spec); }

enum channel_result { CHANNEL_FAULT, CHANNEL_MISMATCH, CHANNEL_MATCH };
static enum channel_result link_channel(volatile uint32_t *d,void *iface) {
    struct sta_link *l=bus->link;
    unsigned first[3]={0},last[3]={0};
    if(!scan_command(d,iface,SCAN_GET_CHANNEL,first,sizeof first))return CHANNEL_FAULT;
    l->channel=first[0];l->scan_channel=first[2];
    l->check=6;
    unsigned primary=bus->target_channel,narrow=sta_primary_spec(primary),center=air_center80(primary);
    if(!narrow || !bus->scan->allowed[primary] || l->center_conflict)return CHANNEL_MISMATCH;
    /* Probe requests stay on the verified 20 MHz scan channel. */
    if(l->kind==0x40)
        return first[0]==primary && (!first[2] || first[2]==primary)?CHANNEL_MATCH:CHANNEL_MISMATCH;
    l->width=l->primary=l->live_spec=l->spec_error=0;
    if(first[2])return CHANNEL_MISMATCH;
    if(first[0]==primary) {
        if(l->sending || l->kind==0x84 || l->data_mode) {
            unsigned bytes=bus->hold->length-bus->hold->header;
            if(l->header_flags || l->tx_spec!=narrow || l->probe_spec!=l->tx_spec ||
               (l->probe_bytes!=bytes && l->probe_bytes!=bytes+4) ||
               l->tx_bytes!=l->length-l->header+(l->probe_bytes-bytes))return CHANNEL_MISMATCH;
        }
        l->primary=primary;l->width=20;
        return CHANNEL_MATCH;
    }
    if(!sta_channel_width(primary,l->tx_spec) || (l->tx_spec&255)!=first[0])return CHANNEL_MISMATCH;
    /* The station iovar may still describe the pre-join channel. Bracket
     * it with stable radio samples and require the sideband in this
     * queue's actual long TX header. Cross-check the layout against the
     * successful 20 MHz probe, including consistent FCS accounting. */
    int spec=0;
    if(!guarded_query(d,iface,STA_CHANSPEC,&spec,sizeof spec,&l->spec_error))return CHANNEL_FAULT;
    l->live_spec=(unsigned)spec;
    if(!scan_command(d,iface,SCAN_GET_CHANNEL,last,sizeof last))return CHANNEL_FAULT;
    if(first[0]!=last[0] || first[1]!=last[1] || last[2] || l->spec_error ||
       l->header_flags || l->probe_spec!=narrow || (l->tx_spec&255)!=first[0])return CHANNEL_MISMATCH;
    unsigned probe_bytes=bus->hold->length-bus->hold->header;
    if((l->probe_bytes!=probe_bytes && l->probe_bytes!=probe_bytes+4) ||
       l->tx_bytes!=l->length-l->header+(l->probe_bytes-probe_bytes))return CHANNEL_MISMATCH;
    unsigned width=sta_channel_width(primary,l->tx_spec),advertised=sta_channel_width(primary,l->peer_spec);
    if(!width || (l->peer_spec && !advertised) || (l->probe_center && l->probe_center!=center) ||
       (advertised<width && (!center || l->probe_center!=center)))return CHANNEL_MISMATCH;
    if(l->live_spec!=l->tx_spec) {
        /* Only the exact observed channel-1 startup setting can stay
         * parked. Both peer observations and the packet must agree. */
        if(l->startup_error || result->channel!=1 || l->startup_spec!=0x1001 ||
           l->live_spec!=l->startup_spec || width!=80 || !center ||
           l->peer_spec!=l->tx_spec || l->probe_center!=center)return CHANNEL_MISMATCH;
    }
    l->width=width;l->primary=primary;
    return CHANNEL_MATCH;
}

static bool link_validate(volatile uint32_t *d,void *iface,unsigned seq) {
    struct sta_link *l=bus->link;
    if(!link_frame(seq))return false;
    unsigned kind=l->kind,tx_spec=l->tx_spec,tx_bytes=l->tx_bytes,flags=l->header_flags;
    enum channel_result status=link_channel(d,iface);
    if(status==CHANNEL_FAULT || !live_queue(d) || d[MAC_CTL]!=listening_control())return false;
    if(!link_frame(seq))return false;
    if(status==CHANNEL_MISMATCH || kind!=l->kind || tx_spec!=l->tx_spec ||
       tx_bytes!=l->tx_bytes || flags!=l->header_flags) {
        l->check=6;
        /* Keep the proposal parked and allow the normal cancellation
         * only when the guarded reads and queue checks succeeded. */
        l->blocked_stage=l->stage;
        return true;
    }
    return true;
}

static bool link_commit(volatile uint32_t *d) {
    struct sta_link *l=bus->link;
    unsigned queue=l->queue;
    volatile uint32_t *q=d+0x200/4+16*queue;
    unsigned base=bus->scan->tx_base[queue],tail=base+16*tx_slot(l,queue,1);
    if(l->sending && l->data_mode && !seal_descriptor(l->queued))return false;
    l->check=7;
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    q[1]=tail;
    result->writes++;
    l->published++;
    for(unsigned i=0;i<500;i++) {
        if(!bus->delay(100) || bus->read(0x80)!=0x18001000 || (bus->read(4)&0x406)!=0x406 ||
           q[2]!=base || q[3]!=0x80000000 || q[0]!=bus->scan->tx_control[queue] ||
           q[1]!=(tail&0xffff) || (q[5]>>28) || (q[4]>>28)>2)abandon_probe();
        if(q[4]!=(0x20000000u|(tail&0xffff)))continue;
        l->finished++;l->done[queue]++;
        if(tail==base)l->tx_wraps[queue]++;
        if(!live_queue(d))abandon_probe();
        l->check=8;
        if(l->kind!=0x40) {
            l->channel_checks++;
            if(l->width>20 && l->live_spec!=l->tx_spec)l->home_checks++;
        }
        if(l->sending && l->kind==0xd0)l->ba_sent++;
        else if(l->sending && l->data_mode)l->data_tx++;
        else if(l->sending && l->proof_step==8)l->m4++;
        else if(l->sending)l->m2++;
        else if(l->data_mode && l->kind==0xd0) {
            l->rxba_sent++;
            l->rxba_queues|=1u<<queue;
            l->rxba_tids|=1u<<l->rxba_tid;
        }
        else if(l->kind==0x84 && l->data_mode)l->sync_sent++;
        else if(l->kind==0x84)l->bar_sent++;
        else if(l->kind==0x40)l->probes++;
        else if(l->kind==0xb0)l->auth++;
        else if(!l->kind)l->assoc++;
        else l->leave++;
        return true;
    }
    abandon_probe();
}

static bool link_publish(volatile uint32_t *d,void *iface) {
    struct sta_link *l=bus->link;
    if(l->sync_parked || l->queued!=l->published+1 || !link_validate(d,iface,l->queued))return false;
    if(l->blocked_stage)return true;
    if(l->sending && l->kind==0xd0)return false;
    return link_commit(d);
}

static bool link_service(volatile uint32_t *d) {
    struct sta_link *l=bus->link;
    struct sta_result *r=result;
    l->mac=d[MAC_CTL];l->irq=d[MAC_IRQ];l->rx_irq=d[RX_IRQ];
    r->rx_after=d[0x230/4];r->rx_error|=d[0x234/4]&0xf0000000;
    if(r->rx_error || !reader_count(r->rx_after,&r->completed) ||
       r->completed>sta_lifetime_limit(bus->personal,MAX_CONSUMED) || !live_queue(d))return false;
    bool rx=r->completed>r->refilled && (l->irq&0x8000) && (l->rx_irq&0x10000);
    if(rx || (l->irq&d[0x12c/4])) {
        if(!l->associated)l->stage=2;
        if(!replenish(d))return false;
    }
    return true;
}

/* Reader advance only proves DMA consumption. Service TX status while
 * still on the peer channel, before allowing the original channel back.
 * A missing release cannot pass, even if teardown later frees the packet. */
static bool link_drain_leave(volatile uint32_t *d) {
    struct sta_link *l=bus->link;
    uint64_t start=bus->now();
    while(l->freed<l->published && l->leave_polls<200 && bus->now()-start<20000) {
        l->leave_polls++;
        if(!link_service(d))return false;
        if(l->freed<l->published && !bus->delay(100))return false;
    }
    l->leave_released=l->freed==l->published && bus->hold->unmaps==l->published;
    return live_queue(d);
}

#include "bcm4360_proof.inc"

/* Service shared RX and TX status under the same interrupt guard.
 * Only a successful association response AND matching STA readback
 * establish the link. A timeout still proceeds to cancellation. */
static bool link_exchange(volatile uint32_t *d,void *iface) {
    struct sta_link *l=bus->link;
    struct sta_probe *p=bus->probe;
    if(!p->consumed)return true;
    if(p->gate==6) {
        /* Finish the last interval before STA can recycle any slot. */
        __atomic_thread_fence(__ATOMIC_ACQUIRE);
        inspect_responses();
    }
    if(p->gate!=7 || !p->matching)return true;
    l->stage=1;
    l->queued=l->published=l->finished=l->probes=l->done[3]=1;
    step(24,"Checking Home association");
    uint64_t start=bus->now(),joined=0,resumed=start;
    for(;l->polls<20000 && bus->now()-start<2000000;l->polls++) {
        if(!link_service(d))return false;
        /* No timer-driven traffic after association. Give the AP at
         * most 100 ms within the original deadline to start WPA2. */
        if(l->associated) {
            if(l->m1 || l->listen_polls>=1000 || bus->now()-joined>=100000)break;
            l->listen_polls++;
            if(!bus->delay(100))return false;
            continue;
        }
        if(l->queued==l->published && !(l->polls&7)) {
            l->stage=3;
            if(!service_timers(d))return false;
        }
        if(l->blocked_stage)break;
        if(l->queued!=l->published) {
            l->stage=4;
            if(!link_publish(d,iface))return false;
            if(l->blocked_stage)break;
        }
        if(l->assoc_reply) {
            l->stage=5;
            uint8_t peer[6]={0};
            if(!guarded_query(d,iface,SCAN_GET_BSSID,peer,sizeof peer,&l->read_error))return false;
            if(!l->read_error) {
                l->associated=!osl_memcmp(peer,bus->join+36,6);
                if(!l->associated || l->m1)break;
                joined=bus->now();
            } else if(l->read_error!=(unsigned)SCAN_NOTASSOCIATED)break;
        }
        if(l->auth_status || l->assoc_status)break;
        /* Yield while awaiting management responses only after the last
         * TX completion. Keep the association deadline and M1 window intact. */
        if(bus->connect_turn && !l->associated && !l->assoc_reply &&
           l->queued==l->published && l->freed==l->published &&
           bus->now()-resumed>=2000) {
            if(!connect_turn(d))return false;
            resumed=bus->now();
        }
        if(!bus->delay(100))return false;
    }
    if(l->associated && bus->proof && !link_proof(d,iface,start))return false;
    l->stage=6;
    return true;
}
