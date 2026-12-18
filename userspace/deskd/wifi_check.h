/* Unattended internal-radio check. Exercise the public control requests
 * against the same row shown by the Settings client, without key input. */
struct home_wifi_check {
    uint64_t owner,generation,selectable_at,connected_at,scanning,previous_packets;
    unsigned scan_samples,cycles;
    unsigned phase;
    char *directory;
    long http_pid;
    unsigned completed;
    uint64_t idle_us;
};

static int home_wifi_check_step(struct home_wifi_check *c,uint64_t now) {
    struct srv_wifi_snapshot view;
    if(srv_wifi_snapshot(c->owner,&view)!=SRV_WIFI_OK)return -1;
    if(!c->owner && view.flags==SRV_WIFI_SCANNING) {
        if(!view.owner || view.adapter_count!=1 || view.generation || view.count ||
           view.selected!=SRV_WIFI_NONE || strcmp(view.adapter,"Broadcom BCM4360") ||
           (c->scanning && c->scanning!=view.owner))return -1;
        c->scanning=view.owner;
        ++c->scan_samples;
        return 0;
    }
    if(!c->scanning || view.owner==c->scanning)return -1;
    bool personal=(view.flags&SRV_WIFI_PERSONAL)!=0;
    unsigned index=0;
    if(personal) {
        if(!view.count || view.count>SRV_WIFI_ROWS)return -1;
        unsigned found=0;
        for(unsigned i=0;i<view.count;i++)if(view.row[i].flags&SRV_WIFI_ROW_PROVISIONED) {
            index=i;
            ++found;
        }
        if(found!=1)return -1;
    } else if(view.count!=1)return -1;
    if(!view.owner || !view.generation || view.adapter_count!=1 ||
       strcmp(view.adapter,"Broadcom BCM4360") || view.row[index].channel!=161 ||
       view.row[index].index!=index || !(view.row[index].flags&SRV_WIFI_ROW_SELECTABLE) ||
       (c->owner && view.owner!=c->owner))return -1;
    const unsigned base=SRV_WIFI_READY|SRV_WIFI_CONTROL|(personal?SRV_WIFI_PERSONAL:0);
    struct srv_wifi_select request={.version=SRV_WIFI_VERSION,.size=sizeof request,
        .owner=view.owner,.generation=view.generation,.index=index};
    if(c->phase==3 && view.flags==(base|SRV_WIFI_DISCONNECTED)) {
        struct srv_net_status_info idle;
        if(view.generation!=c->generation+1 || view.selected!=SRV_WIFI_NONE ||
           srv_net_status_info(&idle) || idle.worker_started || idle.dhcp_configured ||
           idle.local_ip || idle.tcp_connection_count)return -1;
        request.generation=c->generation;
        if(srv_wifi_connect(&request)!=SRV_WIFI_STALE)return -1;
        ++c->cycles;
        if(c->cycles==(c->directory?3u:2u)) {
            c->phase=4;
            return 1;
        }
        request.generation=view.generation;
        if(srv_wifi_connect(&request)!=SRV_WIFI_OK)return -1;
        c->generation=view.generation;
        c->previous_packets=idle.rx_worker_packets;
        c->phase=1;
        return 0;
    }
    if(c->owner && view.generation!=c->generation)return -1;
    if(!c->phase) {
        if(view.flags!=base || view.selected!=SRV_WIFI_NONE)return -1;
        if(!c->owner)c->selectable_at=now;
        c->owner=view.owner;
        c->generation=view.generation;
        if(now<c->selectable_at)return -1;
        if(c->directory && now-c->selectable_at<3000000)return 0;
        if(srv_wifi_connect(&request)!=SRV_WIFI_OK)return -1;
        c->phase=1;
        return 0;
    }
    if(c->phase==1 && view.flags==(base|SRV_WIFI_CONNECTING))return 0;
    if(c->phase==3 && view.flags==(base|SRV_WIFI_DISCONNECTING))return 0;
    struct srv_net_status_info net;
    if(srv_net_status_info(&net))return -1;
    if(c->phase==3) {
        if(c->directory || view.flags!=(base|SRV_WIFI_CLOSED) || view.selected!=SRV_WIFI_NONE ||
           net.worker_started || net.dhcp_configured || net.local_ip || net.tcp_connection_count)return -1;
        ++c->cycles;
        c->phase=4;
        return 1;
    }
    if(view.flags!=(base|SRV_WIFI_CONNECTED) || view.selected!=index ||
       !net.worker_started || !net.dhcp_configured || !net.local_ip ||
       !(net.link_flags&SRV_NET_LINK_UP))return -1;
    /* Exercise a complete lease without starting a client. Background
     * station traffic may still arrive while the desktop is idle. */
    bool idle_lease=c->directory && c->cycles==1;
    if(c->phase==1) {
        c->connected_at=now;
        c->phase=2;
        if(c->directory && !idle_lease) {
            c->http_pid=home_http_start(c->directory,c->completed+1);
            if(c->http_pid<=0) { c->http_pid=0;return -1; }
            return 0;
        }
    }
    if(idle_lease) {
        if(now<c->connected_at || c->http_pid || c->completed!=1)return -1;
        c->idle_us=now-c->connected_at;
        if(c->idle_us<2000000)return 0;
    } else if(c->directory) {
        if(c->http_pid) {
            uint64_t status=UINT64_MAX;
            long done=srv_wait(c->http_pid,&status,SRV_WAIT_NOHANG);
            if(!done || done==SRV_ERR_INTR)return 0;
            if(done!=c->http_pid)return -1;
            c->http_pid=0;
            home_http_record(c->completed+1,status,now-c->connected_at);
            if(status)return -1;
            ++c->completed;
        }
        if(c->completed!=(c->cycles?2u:1u))return -1;
    } else if(now-c->connected_at<5000000u)return 0;
    if(net.rx_worker_packets<c->previous_packets || (!idle_lease && net.rx_worker_packets-c->previous_packets<5) ||
       net.tcp_connection_count || net.pending_count)return 0;
    /* Exit through the normal Home path while the third lease is live.
     * The controller must observe process exit before it tears down Wi-Fi. */
    if(c->directory && c->cycles==2) {
        ++c->cycles;
        c->phase=5;
        return 1;
    }
    request.index=SRV_WIFI_NONE;
    if(srv_wifi_disconnect(&request)!=SRV_WIFI_OK)return -1;
    c->phase=3;
    return 0;
}
