/* Private STA 6.30 passive discovery. The command list is closed, the
 * wildcard SSID is empty and the driver has no transmit DMA permission. */
enum { SCAN_GET_CHANNEL=29, SCAN_GET_PASSIVE=48, SCAN_SET_PASSIVE=49,
       SCAN_START=50, SCAN_RESULTS=51 };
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
static bool scan_command(volatile uint32_t *d,void *iface,unsigned cmd,void *data,unsigned bytes) {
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
    s->error=(unsigned)rc;
    unsigned done;
    if(rc || r->refused || !live_queue(d))return false;
    s->mac=d[MAC_CTL];
    if(cmd==SCAN_START)s->start_mac=s->mac;
    return reader_count(d[0x230/4],&done) &&
        valid_span(r->initial_base,r->refill_target,r->refilled) &&
        keep_listening(d,s->mac,&s->refreshes,cmd==SCAN_START);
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

static bool poll_scan(volatile uint32_t *d,void *iface) {
    struct sta_scan *s=bus->scan;
    unsigned ch[3]={0};
    s->polls++;
    if(s->status || !scan_command(d,iface,SCAN_GET_CHANNEL,ch,sizeof ch))return false;
    s->hw_channel=ch[0];
    s->scan_channel=ch[2];
    /* Do not interpret idle on the first poll as completion. Both a
     * channel excursion and return to idle are required. Some STA
     * configurations deliver no host event without an event mask. */
    if(ch[2]) {
        if(ch[2]>=197 || !s->allowed[ch[2]])return false;
        if(!s->visited[ch[2]]) {
            s->visited[ch[2]]=true;
            s->visits++;
        }
        return true;
    }
    /* A gap between dwells is not a completed scan. Let the driver
     * return to its home channel and release its wake override. */
    if(s->visits<2 || s->delta || s->tx_paused || ch[0]!=result->channel)return true;
    s->phase=5;
    s->data[0]=sizeof s->data;
    if(!scan_command(d,iface,SCAN_RESULTS,s->data,sizeof s->data) || s->status)return false;
    s->bytes=s->data[0];
    s->version=s->data[1];
    s->count=s->data[2];
    s->phase=6;
    s->complete=s->bytes>=12 && s->bytes<=sizeof s->data && s->version==109 &&
        s->count && s->count<=(s->bytes-12)/128;
    return s->complete;
}
