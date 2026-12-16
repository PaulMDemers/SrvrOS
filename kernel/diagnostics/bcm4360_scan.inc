/* Private STA 6.30 passive discovery. The command list is closed, the
 * optional SSID filter never enables probes or transmit DMA. */
enum { SCAN_GET_INFRA=19, SCAN_GET_AUTH=21, SCAN_GET_BSSID=23, SCAN_GET_CHANNEL=29, SCAN_GET_PASSIVE=48, SCAN_SET_PASSIVE=49,
       SCAN_START=50, SCAN_RESULTS=51, SCAN_GET_WSEC=133, SCAN_SET_WSEC=134,
       SCAN_GET_VAR=262, SCAN_SET_VAR=263, SCAN_NOTASSOCIATED=-17,
       STA_WPA2_PSK=0x80, STA_AES=4,
       SCAN_SHORT=-14, SCAN_BUSY=-16, SCAN_NOTREADY=-25 };
struct scan_call {
    void *iface;
    unsigned command;
    void *data;
    unsigned bytes;
};

int bcm4360_scan_service(void *ctx) {
    const struct scan_call *call=ctx;
    if(!servicing || !firing || !controller || !call || !bus->scan)return -1;
    return wlc_ioctl(controller,call->command,call->data,call->bytes,call->iface);
}

/* Like timers, these synchronous ioctls may never post or retire buffers.
 * The STA callback and the owner's postcondition run on the boot CPU. */
static bool guarded_query(volatile uint32_t *d,void *iface,unsigned cmd,void *data,
                          unsigned bytes,unsigned *error) {
    struct sta_scan *s=bus->scan;
    struct sta_result *r=result;
    if(r->refused || !live_queue(d) || d[MAC_CTL]!=listening_control())return false;
    struct scan_call call={iface,cmd,data,bytes};
    int rc=-1;
    s->query=cmd!=SCAN_START;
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
    bool station=cmd<=SCAN_GET_BSSID || cmd>=SCAN_GET_WSEC;
    if(!station)s->mac=raw;
    if(!reader_count(d[0x230/4],&done) ||
       !valid_span(r->initial_base,r->refill_target,r->refilled))return false;
    if(rc || station)return raw==listening_control();
    return keep_listening(d,raw,&s->refreshes,cmd==SCAN_START);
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
    s->policy_restored=!*restore;
    return s->policy_restored;
}

/* Read the station address twice, straddling the policy trial. Do not
 * assume that the factory address is the active interface address. */
static bool station_identity(volatile uint32_t *d,void *iface,bool confirm) {
    struct sta_scan *s=bus->scan;
    unsigned infra=0,auth=UINT32_MAX,rc=0;
    _Alignas(4) uint8_t addr[32]="cur_etheraddr";
    if(!guarded_query(d,iface,SCAN_GET_INFRA,&infra,4,&rc))return false;
    if(!rc && !guarded_query(d,iface,SCAN_GET_AUTH,&auth,4,&rc))return false;
    if(!rc && !guarded_query(d,iface,SCAN_GET_VAR,addr,sizeof addr,&rc))return false;
    if(rc) { s->station_error=rc;return true; }
    s->infra=infra;s->auth=auth;
    unsigned any=0,diff=0;
    for(unsigned i=0;i<6;i++) {
        any|=addr[i];diff|=addr[i]^s->station[i];
    }
    if(!any || (addr[0]&1) || infra!=1 || auth!=0 || (confirm && diff))return true;
    if(!confirm)osl_memcpy(s->station,addr,6);
    s->station_ready|=confirm?2:1;
    return true;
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
    if(bus->focused && bus->focused->complete && !station_identity(d,iface,false))return false;
    if(!station_policy(d,iface))return false;
    return !s->station_ready || station_identity(d,iface,true);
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
