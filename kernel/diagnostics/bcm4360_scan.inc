/* Private STA 6.30 passive discovery. The command list is closed, the
 * wildcard SSID is empty and the driver has no transmit DMA permission. */
enum { SCAN_GET_CHANNEL=29, SCAN_GET_PASSIVE=48, SCAN_SET_PASSIVE=49,
       SCAN_START=50, SCAN_RESULTS=51, SCAN_GET_WSEC=133, SCAN_GET_VAR=262,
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
    if(cmd!=SCAN_GET_VAR && cmd!=SCAN_GET_WSEC)s->mac=raw;
    if(!reader_count(d[0x230/4],&done) ||
       !valid_span(r->initial_base,r->refill_target,r->refilled))return false;
    if(rc || cmd==SCAN_GET_VAR || cmd==SCAN_GET_WSEC)return raw==listening_control();
    return keep_listening(d,raw,&s->refreshes,cmd==SCAN_START);
}

static bool scan_command(volatile uint32_t *d,void *iface,unsigned cmd,void *data,unsigned bytes) {
    return guarded_query(d,iface,cmd,data,bytes,&bus->scan->error) && !bus->scan->error;
}

static bool start_scan(volatile uint32_t *d,void *iface) {
    struct sta_scan *s=bus->scan;
    unsigned on=1,ssid[9]={0};
    s->phase=1;
    if(!scan_command(d,iface,SCAN_SET_PASSIVE,&on,sizeof on))return false;
    s->phase=2;
    if(!scan_command(d,iface,SCAN_GET_PASSIVE,&s->passive,sizeof s->passive) || s->passive!=1)return false;
    s->phase=3;
    if(!scan_command(d,iface,SCAN_START,ssid,sizeof ssid))return false;
    s->phase=4;
    return true;
}

/* Read-only capability checks for the next connection stage. Record
 * only ioctl outcomes. A readable setting does not establish that STA
 * can complete authentication. No key, peer or network is selected. */
static bool station_queries(volatile uint32_t *d,void *iface) {
    struct sta_scan *s=bus->scan;
    unsigned wsec=0;
    _Alignas(4) char auth[]="wpa_auth",supp[]="sup_wpa";
    if(!guarded_query(d,iface,SCAN_GET_WSEC,&wsec,sizeof wsec,&s->wsec_error))return false;
    s->probes++;
    if(!s->wsec_error)s->readable|=1;
    if(!guarded_query(d,iface,SCAN_GET_VAR,auth,sizeof auth,&s->auth_error))return false;
    s->probes++;
    if(!s->auth_error)s->readable|=2;
    if(!guarded_query(d,iface,SCAN_GET_VAR,supp,sizeof supp,&s->supp_error))return false;
    s->probes++;
    if(!s->supp_error)s->readable|=4;
    return true;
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
    if(s->bytes<12 || s->bytes>s->capacity || s->version!=109 || !s->count ||
       s->count>(s->bytes-12)/128 || !station_queries(d,iface))return false;
    if(s->partials && s->home_reads<2)return false;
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
