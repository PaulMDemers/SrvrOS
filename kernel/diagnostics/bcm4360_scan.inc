/* Private STA 6.30 passive discovery. The command list is closed, the
 * optional SSID filter never enables probes or transmit DMA. */
enum { SCAN_GET_INFRA=19, SCAN_SET_INFRA=20, SCAN_GET_AUTH=21, SCAN_GET_BSSID=23, STA_SET_SSID=26, SCAN_GET_CHANNEL=29, STA_SET_CHANNEL=30, SCAN_GET_PASSIVE=48, SCAN_SET_PASSIVE=49,
       SCAN_START=50, SCAN_RESULTS=51, STA_CANCEL=52, SCAN_GET_WSEC=133, SCAN_SET_WSEC=134,
       SCAN_GET_VAR=262, SCAN_SET_VAR=263, SCAN_NOTASSOCIATED=-17,
       STA_WPA2_PSK=0x80, STA_AES=4,
       SCAN_SHORT=-14, SCAN_BUSY=-16, SCAN_UNSUPPORTED=-23, SCAN_NOTREADY=-25,
       /* Internal calls, never forwarded as ioctl numbers. */
       STA_PUBLIC=0x10000, STA_NAMED_AUTH, STA_CONFIGURE, STA_CHANSPEC, STA_M2, STA_AGG_STATE };
static int proof_submit(void *iface);
struct scan_call {
    void *iface;
    unsigned command;
    void *data;
    unsigned bytes;
};

/* Public AMD64 wlc_pub_t prefix from the pinned STA wlc_pub.h.
 * Use only the active adapter's allocation and verify its backpointer
 * and D11 revision before copying the address. */
struct sta_public_prefix {
    void *wlc;
    uint8_t address[6];
    unsigned unit,corerev;
};
_Static_assert(offsetof(struct sta_public_prefix,address)==8 &&
               offsetof(struct sta_public_prefix,corerev)==20,"STA public ABI");

static int public_address(const void *p,void *out) {
    struct sta_public_prefix pub;
    if(!inside((uintptr_t)p,(uintptr_t)bus->pool,used,sizeof pub))return 1;
    osl_memcpy(&pub,p,sizeof pub);
    if(pub.wlc!=controller || pub.unit || pub.corerev!=result->rev.core)return 2;
    osl_memcpy(out,pub.address,6);
    return 0;
}

/* Both Boolean controls are SET_DOWN in the pinned STA. Configure only
 * the private proof instance, before wlc_up and before any DMA. Its
 * lifetime ends at detach. Keep WME, RX aggregation and the station
 * security policy independent of TX block-ack initiation. */
enum { AGG_TX_OFF=1, AGG_MANUAL=2 };
static const char *agg_name(unsigned mode) {
    return mode==AGG_TX_OFF?"ampdu_tx":"ampdu_manual_mode";
}
static bool agg_setup_safe(void) {
    return starting && !servicing && !result->refused && !result->active &&
           result->step==6 && (bus->read(4)&0x406)==0x402;
}
static int proof_aggregation(void) {
    struct sta_link *l=bus->link;
    if(!l || l->agg_mode || !agg_setup_safe())return -1;
    for(unsigned mode=AGG_TX_OFF;mode<=AGG_MANUAL;mode++) {
        int expected=mode==AGG_MANUAL,actual=-1;
        unsigned *error=mode==AGG_TX_OFF?&l->agg_tx_error:&l->agg_manual_error;
        int rc=wlc_iovar_setint(controller,agg_name(mode),expected);
        if(!agg_setup_safe())return -1;
        if(!rc) {
            rc=wlc_iovar_getint(controller,agg_name(mode),&actual);
            if(!agg_setup_safe())return -1;
            if(!rc && actual!=expected)rc=-1;
        }
        *error=(unsigned)rc;
        if(!rc) {
            l->agg_mode=mode;
            l->agg_checks=1;
            return 0;
        }
    }
    return -1;
}

int bcm4360_scan_service(void *ctx) {
    const struct scan_call *call=ctx;
    if(!controller || !call || !bus->scan)return -1;
    if(call->command==STA_CONFIGURE) {
        if(!starting || servicing || result->step!=6 || result->active ||
           (bus->read(4)&0x406)!=0x402)return -1;
        bus->scan->set_infra=wlc_set(controller,SCAN_SET_INFRA,1);
        if(result->refused || (bus->read(4)&0x406)!=0x402)return -1;
        bus->scan->set_auth=wlc_iovar_setint(controller,"auth",0);
        if(bus->proof)return proof_aggregation();
        return 0;
    }
    if(!servicing || !firing)return -1;
    if(call->command==STA_AGG_STATE) {
        struct sta_link *l=bus->link;
        if(!bus->proof || !l || !holding() || !bus->scan->query || !call->data ||
           call->bytes!=sizeof(int) || (l->agg_mode!=AGG_TX_OFF && l->agg_mode!=AGG_MANUAL))return -1;
        return wlc_iovar_getint(controller,agg_name(l->agg_mode),call->data);
    }
    if(call->command==STA_M2)
        return !call->data && !call->bytes && bus->proof?proof_submit(call->iface):-1;
    if(call->command==STA_PUBLIC)return call->bytes==6?public_address(wlc_pub(controller),call->data):-1;
    if(call->command==STA_CHANSPEC)
        return holding() && bus->link && (bus->hold->phase==1 || bus->link->stage) && call->bytes==4?
            wlc_iovar_getint(controller,"chanspec",call->data):-1;
    if(call->command==STA_NAMED_AUTH)
        return call->bytes==4?wlc_iovar_getint(controller,"auth",call->data):-1;
    return wlc_ioctl(controller,call->command,call->data,call->bytes,call->iface);
}

/* Synchronous calls cannot submit RX buffers or publish TX descriptors.
 * The STA callback and the owner's postcondition run on the boot CPU. */
static bool guarded_query(volatile uint32_t *d,void *iface,unsigned cmd,void *data,
                          unsigned bytes,unsigned *error) {
    struct sta_scan *s=bus->scan;
    struct sta_result *r=result;
    if(r->refused || !live_queue(d) || d[MAC_CTL]!=listening_control())return false;
    struct scan_call call={iface,cmd,data,bytes};
    int rc=-1;
    bool move=cmd==SCAN_START || (holding() && (cmd==STA_SET_SSID || cmd==STA_CANCEL || cmd==STA_M2 || cmd==STA_SET_CHANNEL));
    s->query=!move;
    began=bus->now();
    servicing=firing=true;
    if(!bus->watch(bcm4360_scan_service,&call,&rc,r))timeout(POLL_TIMEOUT,25);
    servicing=firing=false;
    s->query=false;
    *error=(unsigned)rc;
    unsigned done;
    if(r->refused || scan_failed(s) || !live_queue(d))return false;
    unsigned raw=d[MAC_CTL];
    if(cmd==SCAN_START)s->start_mac=raw;
    bool station=cmd<=SCAN_GET_BSSID || (cmd>=SCAN_GET_WSEC && cmd!=STA_M2);
    if(!station && !holding())s->mac=raw;
    if(!reader_count(d[0x230/4],&done) ||
       !valid_span(r->initial_base,r->refill_target,r->refilled))return false;
    if(rc || station)return raw==listening_control();
    return keep_listening(d,raw,&s->refreshes,move);
}

static bool scan_command(volatile uint32_t *d,void *iface,unsigned cmd,void *data,unsigned bytes) {
    return guarded_query(d,iface,cmd,data,bytes,&bus->scan->error) && !bus->scan->error;
}

static bool filtering(void) {
    return bus->focused && !bus->focused->complete && bus->target_channel &&
        bus->target_channel<197 && bus->scan->allowed[bus->target_channel];
}

static bool start_scan(volatile uint32_t *d,void *iface) {
    struct sta_scan *s=bus->scan;
    unsigned on=1,ssid[9]={0};
    if(filtering()) {
        if(!bus->target || !bus->target_size || bus->target_size>32 || bus->focused==s)return false;
        ssid[0]=bus->target_size;
        osl_memcpy(ssid+1,bus->target,ssid[0]);
    }
    s->phase=1;
    if(!scan_command(d,iface,SCAN_SET_PASSIVE,&on,sizeof on))return false;
    s->phase=2;
    if(!scan_command(d,iface,SCAN_GET_PASSIVE,&s->passive,sizeof s->passive) || s->passive!=1)return false;
    s->phase=3;
    if(!scan_command(d,iface,SCAN_START,ssid,sizeof ssid))return false;
    s->phase=4;
    return true;
}

/* No peer, key or join request. Never continue inside STA after a
 * guard refusal. An ordinary ioctl error still permits rollback. */
static bool unassociated(volatile uint32_t *d,void *iface,unsigned *error) {
    _Alignas(4) uint8_t peer[6]={0};
    if(!guarded_query(d,iface,SCAN_GET_BSSID,peer,sizeof peer,error))return false;
    if(*error!=(unsigned)SCAN_NOTASSOCIATED)return false;
    *error=0;
    return true;
}

static bool policy_io(volatile uint32_t *d,void *iface,bool write,bool auth,
                      unsigned value,unsigned *error) {
    /* iovar parameter follows the terminating NUL without alignment. */
    _Alignas(4) char name[sizeof "wpa_auth"+4]="wpa_auth";
    unsigned word=write?value:~value,rc=0;
    if(auth && write)osl_memcpy(name+sizeof "wpa_auth",&word,4);
    unsigned cmd=auth?(write?SCAN_SET_VAR:SCAN_GET_VAR):(write?SCAN_SET_WSEC:SCAN_GET_WSEC);
    if(!guarded_query(d,iface,cmd,auth?(void *)name:(void *)&word,
                      auth?(write?sizeof name:sizeof "wpa_auth"):sizeof word,&rc))return false;
    if(!write && auth)osl_memcpy(&word,name,4);
    if(!*error && (rc || (!write && word!=value)))*error=rc?rc:1;
    return true;
}

static void check_station_sample(struct sta_scan *s,unsigned bit,unsigned infra,
                                 unsigned auth,int named,const uint8_t *addr,const uint8_t *pub) {
    s->station_samples++;
    const unsigned errors[]={s->read_infra,s->read_auth,s->named_auth,s->read_addr};
    unsigned sources=0;
    for(unsigned i=0;i<4;i++) {
        if(!errors[i])sources|=1u<<i;
        else if(errors[i]!=(unsigned)SCAN_UNSUPPORTED && !s->station_error)s->station_error=errors[i];
    }
    if(!s->station_error) {
        if(s->set_infra)s->station_error=s->set_infra;
        else if(s->set_auth)s->station_error=s->set_auth;
        else if(s->read_public)s->station_error=s->read_public;
        else if(!(sources&6))s->station_error=(unsigned)SCAN_UNSUPPORTED;
        else if((!s->read_infra && infra!=1) || (!s->read_auth && auth) ||
                (!s->named_auth && named))s->station_error=3;
        else if(!(pub[0]|pub[1]|pub[2]|pub[3]|pub[4]|pub[5]) || (pub[0]&1) ||
                (!s->read_addr && osl_memcmp(pub,addr,6)))s->station_error=4;
        else if(bit!=1 && (s->station_sources!=sources || osl_memcmp(pub,s->station,6)))s->station_error=5;
    }
    if(!s->station_error) {
        if(bit==1) {
            osl_memcpy(s->station,pub,6);
            s->station_sources=sources;
            s->infra=1;
            s->auth=0;
        }
        s->station_ready|=bit;
    }
}

/* Collect each result independently. A missing legacy getter is distinct
 * from a successful but inconsistent response. Only BCME_UNSUPPORTED
 * permits an alternate source, and the source set must remain stable. */
static bool station_identity(volatile uint32_t *d,void *iface,unsigned bit) {
    struct sta_scan *s=bus->scan;
    unsigned infra=UINT32_MAX,auth=UINT32_MAX;
    int named=-1;
    uint8_t pub[6]={0};
    _Alignas(4) uint8_t addr[32]="cur_etheraddr";
    if(!guarded_query(d,iface,SCAN_GET_INFRA,&infra,4,&s->read_infra) ||
       !guarded_query(d,iface,SCAN_GET_AUTH,&auth,4,&s->read_auth) ||
       !guarded_query(d,iface,STA_NAMED_AUTH,&named,4,&s->named_auth) ||
       !guarded_query(d,iface,SCAN_GET_VAR,addr,sizeof addr,&s->read_addr) ||
       !guarded_query(d,iface,STA_PUBLIC,pub,sizeof pub,&s->read_public))return false;
    check_station_sample(s,bit,infra,auth,named,addr,pub);
    return true;
}

#include "bcm4360_probe.inc"
#include "bcm4360_link.inc"

/* One scoped request to the local STA. Keep RX serviced if STA first
 * listens for a beacon. Stop on its first TX producer, which the MMIO
 * adapter consumes without writing hardware. No keys or data traffic. */
static bool hold_join(volatile uint32_t *d,void *iface) {
    struct sta_hold *h=bus->hold;
    struct sta_scan *s=bus->scan;
    struct sta_result *r=result;
    if(!h || h->phase || !bus->join || !s->live_peer || !s->policy_verified ||
       s->station_ready!=3 || s->station_error || s->tx_paused || s->delta ||
       s->scan_channel || s->hw_channel!=r->channel || r->tx_maps ||
       !live_queue(d) || empty_tx_heads(s)!=15)return false;
    _Alignas(4) uint8_t request[50];
    osl_memcpy(request,bus->join,sizeof request);
    if(request[0]!=bus->target_size || request[1] || request[2] || request[3] ||
       osl_memcmp(request+4,bus->target,bus->target_size) || (request[36]&1) ||
       request[44]!=1 || request[45] || request[46] || request[47] ||
       request[48]!=bus->target_channel || request[49]!=0xd0)return false;
    step(23,bus->probe?"Preparing one directed Home probe":"Submitting the Home join with transmit queues held");
    h->phase=1;h->active=true;
    /* Snapshot the station setting while the hardware is still on the
     * verified startup channel. A later identical value is not evidence
     * of the channel used by the pending management packet. */
    if(bus->link) {
        int spec=0;
        if(!guarded_query(d,iface,STA_CHANSPEC,&spec,sizeof spec,&bus->link->startup_error)) {
            osl_memset(request,0,sizeof request);
            return false;
        }
        bus->link->startup_spec=(unsigned)spec;
    }
    bool called=guarded_query(d,iface,STA_SET_SSID,request,sizeof request,&h->error);
    osl_memset(request,0,sizeof request);
    if(!called)return false;
    h->phase=2;
    uint64_t start=bus->now();
    while(!h->error && !h->held && h->waits<20000 && bus->now()-start<2000000) {
        if(!(h->waits&63) && !service_timers(d))return false;
        if(h->held)break;
        r->rx_after=d[0x230/4];
        r->rx_error|=d[0x234/4]&0xf0000000;
        if(r->rx_error || (r->rx_after>>28)>2 || !reader_count(r->rx_after,&r->completed))return false;
        if(r->completed>r->refilled && (d[MAC_IRQ]&0x8000) && (d[RX_IRQ]&0x10000)) {
            if(!replenish(d))return false;
            if(h->held)break;
        }
        h->waits++;
        if(!bus->delay(100))return false;
    }
    if(bus->probe && !h->error && h->held)probe_once(d,iface);
    if(bus->link && !link_exchange(d,iface))return false;
    h->phase=3;
    /* Cancel even when the driver accepted the command asynchronously.
     * A stale/no-link response is acceptable only with an idle readback. */
    unsigned reason[3]={bus->link && bus->link->associated?STA_DISASSOC_LEAVING:STA_DEAUTH_LEAVING,0,0};
    osl_memcpy(reason+1,bus->join+36,6);
    if(!guarded_query(d,iface,STA_CANCEL,reason,sizeof reason,&h->cancel) ||
       (h->cancel && h->cancel!=(unsigned)SCAN_NOTASSOCIATED))return false;
    if(bus->link && !bus->link->blocked_stage && bus->link->queued!=bus->link->published &&
       !link_publish(d,iface))return false;
    if(bus->link && bus->link->leave && !link_drain_leave(d))return false;
    h->phase=4;
    unsigned ch[3]={0},home=r->channel;
    if(!scan_command(d,iface,SCAN_GET_CHANNEL,ch,sizeof ch))return false;
    if(ch[0]!=home || ch[2] || s->delta) {
        if(!scan_command(d,iface,STA_SET_CHANNEL,&home,sizeof home) ||
           !scan_command(d,iface,SCAN_GET_CHANNEL,ch,sizeof ch))return false;
    }
    if(ch[0]!=r->channel || ch[2] || s->tx_paused || s->delta || !live_queue(d))return false;
    h->active=false;
    h->phase=5;
    return true;
}

static bool station_policy(volatile uint32_t *d,void *iface) {
    struct sta_scan *s=bus->scan;
    unsigned *err=&s->policy_error,*restore=&s->restore_error;
    s->policy_step=1;
    if(!unassociated(d,iface,err))return false;
    s->policy_step=2;
    if(!policy_io(d,iface,true,true,STA_WPA2_PSK,err))return false;
    if(!*err) {
        s->policy_step=3;
        if(!policy_io(d,iface,true,false,STA_AES,err))return false;
    }
    if(!*err) {
        s->policy_step=4;
        if(!policy_io(d,iface,false,true,STA_WPA2_PSK,err) ||
           !policy_io(d,iface,false,false,STA_AES,err))return false;
        s->policy_verified=!*err;
    }
    if(s->policy_verified && s->station_ready==1) {
        if(!station_identity(d,iface,2))return false;
        if(s->station_ready==3 && bus->prepare_peer)
            s->live_peer=bus->prepare_peer();
        if(s->live_peer && bus->hold && !hold_join(d,iface))return false;
    }
    /* Restore both controls even if a failed write changed the device. */
    if(!policy_io(d,iface,true,false,s->prior_wsec,restore) ||
       !policy_io(d,iface,true,true,s->prior_auth,restore) ||
       !policy_io(d,iface,false,true,s->prior_auth,restore) ||
       !policy_io(d,iface,false,false,s->prior_wsec,restore))return false;
    unsigned idle=0;
    if(!unassociated(d,iface,&idle)) {
        if(!*restore)*restore=idle?idle:1;
        return false;
    }
    if(bus->link && bus->link->associated && !*restore) {
        bus->link->stage=7;
        bus->link->disconnected=true;
    }
    s->policy_restored=!*restore;
    return s->policy_restored;
}

static bool station_queries(volatile uint32_t *d,void *iface) {
    struct sta_scan *s=bus->scan;
    unsigned wsec=0;
    _Alignas(4) char auth[]="wpa_auth",supp[]="sup_wpa";
    if(!guarded_query(d,iface,SCAN_GET_WSEC,&wsec,sizeof wsec,&s->wsec_error))return false;
    s->probes++;
    if(!s->wsec_error) { s->readable|=1;s->prior_wsec=wsec; }
    if(!guarded_query(d,iface,SCAN_GET_VAR,auth,sizeof auth,&s->auth_error))return false;
    s->probes++;
    if(!s->auth_error) { s->readable|=2;osl_memcpy(&s->prior_auth,auth,4); }
    if(!guarded_query(d,iface,SCAN_GET_VAR,supp,sizeof supp,&s->supp_error))return false;
    s->probes++;
    if(!s->supp_error)s->readable|=4;
    if((s->readable&3)!=3)return true;
    if(bus->focused && bus->focused->complete && !station_identity(d,iface,1))return false;
    if(!station_policy(d,iface))return false;
    return s->station_error || !s->station_ready || station_identity(d,iface,4);
}

/* Match the local STA wrapper's 16 KiB initial buffer. Retry only
 * explicit size or readiness responses under the same scan deadline.
 * Clear the entire list before every attempt, including truncated ones. */
static bool fetch_scan(volatile uint32_t *d,void *iface) {
    struct sta_scan *s=bus->scan;
    s->phase=5;
    if(!s->capacity)s->capacity=16384;
    osl_memset(s->data,0,sizeof s->data);
    s->data[0]=s->capacity;
    s->fetches++;
    if(!guarded_query(d,iface,SCAN_RESULTS,s->data,s->capacity,&s->error))return false;
    if(s->error) {
        if(s->error==(unsigned)SCAN_SHORT && s->capacity<sizeof s->data)
            s->capacity*=2;
        else if((s->error==(unsigned)SCAN_BUSY || s->error==(unsigned)SCAN_NOTREADY) &&
                s->retries<8)s->retries++;
        else return false;
        s->phase=4;
        return true;
    }
    s->bytes=s->data[0];
    s->version=s->data[1];
    s->count=s->data[2];
    if(s->bytes<12 || s->bytes>s->capacity || s->version!=109 || (!s->count && !filtering()) ||
       s->count>(s->bytes-12)/128 || (s->partials && s->home_reads<2))return false;
    if(filtering()) {
        /* Keep the two result buffers independent. Carry the DMA queue
         * ownership and MAC accounting across both scans. Re-prove all
         * scan progress under the original absolute receive deadline. */
        struct sta_scan *first=bus->focused;
        osl_memcpy(first,s,sizeof *s);
        first->complete=true;
        first->phase=6;
        osl_memset(s->data,0,sizeof s->data);
        osl_memset(s->visited,0,sizeof s->visited);
        s->passive=s->polls=s->visits=s->events=s->status=s->visits_low=0;
        s->partials=s->home_reads=s->fetches=s->capacity=s->retries=0;
        s->bytes=s->version=s->count=0;
        return start_scan(d,iface);
    }
    if(!station_queries(d,iface))return false;
    s->phase=6;
    s->complete=true;
    return true;
}

static bool poll_scan(volatile uint32_t *d,void *iface) {
    struct sta_scan *s=bus->scan;
    unsigned ch[3]={0};
    s->polls++;
    if(scan_failed(s) || !scan_command(d,iface,SCAN_GET_CHANNEL,ch,sizeof ch))return false;
    s->hw_channel=ch[0];
    s->scan_channel=ch[2];
    /* Do not interpret idle on the first poll as completion. Both a
     * channel excursion and return to idle are required. Some STA
     * configurations deliver no host event without an event mask. */
    if(ch[2]) {
        s->home_reads=0;
        if(ch[2]>=197 || !s->allowed[ch[2]])return false;
        if(!s->visited[ch[2]]) {
            s->visited[ch[2]]=true;
            s->visits++;
            if(ch[2]<=14)s->visits_low++;
        }
        return true;
    }
    /* A gap between dwells is not a completed scan. Let the driver
     * return to its home channel and release its wake override. */
    if(s->visits<2 || s->delta || s->tx_paused || ch[0]!=result->channel) {
        s->home_reads=0;
        return true;
    }
    /* A PARTIAL event alone never authorizes a result fetch. Require
     * a second idle observation on the home channel in that case. */
    s->home_reads++;
    if(s->partials && s->home_reads<2)return true;
    return fetch_scan(d,iface);
}
