/* Only the attended Air7,1 image enables this observer. Settings owns
 * selection, credentials and both link transitions. Never synthesize them. */
struct wifi_reconnect {
    enum { REJOIN_OFF, REJOIN_FIRST, REJOIN_LEAVE, REJOIN_SECOND, REJOIN_DONE } phase;
    uint64_t owner,generation;
    long pid;
    bool passed,saved_only;
};

static const char *reconnect_update(struct wifi_reconnect *r,const struct srv_wifi_snapshot *v,
                                    const char *label,bool exiting) {
    if(r->phase==REJOIN_OFF || exiting)return label;
    if(r->pid) {
        uint64_t status=1;
        long done=srv_wait(r->pid,&status,SRV_WAIT_NOHANG);
        if(!done || done==SRV_ERR_INTR)return r->phase==REJOIN_LEAVE?"Testing":"Test 161";
        r->passed=done==r->pid && !status && v && v->owner==r->owner &&
            v->generation==r->generation && (v->flags&SRV_WIFI_CONNECTED);
        desk_log("air71-client: cycle=%u exited=%u status=%llu passed=%u\n",
            r->phase==REJOIN_LEAVE?1u:2u,(unsigned)(done==r->pid),
            (unsigned long long)status,(unsigned)r->passed);
        r->pid=0;
    }
    if(r->phase==REJOIN_DONE)return r->passed?"Net OK":"Net failed";
    if(!v || !v->owner || !v->generation || v->adapter_count!=1 ||
       strcmp(v->adapter,"Broadcom BCM4360") || !(v->flags&SRV_WIFI_PERSONAL) ||
       (r->owner && r->owner!=v->owner))return label;
    if(r->phase==REJOIN_LEAVE) {
        if(v->flags&SRV_WIFI_CONNECTED)return r->passed?"Disconnect":"First failed";
        if(!(v->flags&SRV_WIFI_DISCONNECTED) || v->generation!=r->generation+1 ||
           v->selected!=SRV_WIFI_NONE)return label;
        struct srv_net_status_info net;
        if(srv_net_status_info(&net) || net.worker_started || net.dhcp_configured ||
           net.local_ip || net.tcp_connection_count)return label;
        r->phase=REJOIN_SECOND;
        desk_log("air71-client: disconnected=1 idle=1 generation=%llu\n",(unsigned long long)v->generation);
    }
    bool second=r->phase==REJOIN_SECOND;
    if(!(v->flags&SRV_WIFI_CONNECTED) || v->count>SRV_WIFI_ROWS || v->selected>=v->count)
        return second && (v->flags&SRV_WIFI_DISCONNECTED)?"Join 161":label;
    if(r->saved_only && (!(v->flags&SRV_WIFI_PROFILES) ||
       !(v->row[v->selected].flags&SRV_WIFI_ROW_SAVED)))return label;
    unsigned channel=v->row[v->selected].channel;
    if(second && (channel!=161 || v->generation<=r->generation))return "Need 161";
    char *args[]={"/init","--air-reconnect",second?"2":"1",NULL};
    struct srv_exec_request request={.path=args[0],.argv=args,.flags=SRV_EXEC_BACKGROUND,
        .stdin_fd=0,.stdout_fd=1,.stderr_fd=2};
    long pid=srv_exec(&request);
    r->owner=v->owner;
    r->generation=v->generation;
    r->phase=second?REJOIN_DONE:REJOIN_LEAVE;
    r->passed=false;
    desk_log("air71-client: cycle=%u channel=%u generation=%llu started=%u\n",
        second?2u:1u,channel,(unsigned long long)r->generation,(unsigned)(pid>0));
    if(pid<=0)return second?"Net failed":"First failed";
    r->pid=pid;
    return second?"Test 161":"Testing";
}
