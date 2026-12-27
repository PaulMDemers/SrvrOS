/* Synthetic broadcast frames in the same translated slots as the STA
 * receive tests. The vendor object never supplies a discovery result. */
static bool beacon_batch;
static unsigned beacon_changes;
static void write_beacon(uint8_t *slot,unsigned index) {
    uint8_t packet[128]={0};
    unsigned prefix=index%2?8:6;
    uint8_t *frame=packet+prefix;
    frame[0]=0x80;
    memset(frame+4,0xff,6);
    frame[10]=frame[16]=2;
    frame[15]=frame[21]=index<2?1:index==4?3:index;
    if (index==7) frame[15]++;
    frame[22]=index<<4;
    frame[23]=index>>4;
    frame[32]=100;
    frame[34]=index<2?17:1;
    unsigned n=36;
    frame[n++]=0;
    frame[n++]=index==2?0:4;
    if (index!=2) {
        memcpy(frame+n,index<2?"Lab\0":index==3?"West":"East",4);
        n+=4;
    }
    const uint8_t rates[]={1,1,0x8c};
    memcpy(frame+n,rates,sizeof rates);
    n+=sizeof rates;
    if (index<2) {
        const uint8_t rsn[]={48,18,1,0,0,15,172,4,1,0,0,15,172,4,1,0,0,15,172,2};
        memcpy(frame+n,rsn,sizeof rsn);
        n+=sizeof rsn;
    }
    if (STAGE("default24")) {
        frame[n++]=3;
        frame[n++]=1;
        frame[n++]=index==5?11:6;
    } else {
        frame[n++]=61;
        frame[n++]=22;
        frame[n]=index==5?157:161;
        n+=22;
    }
    assert(prefix+n+4<=sizeof packet);
    uint32_t crc=UINT32_MAX;
    for (unsigned i=0;i<n;i++) {
        crc^=frame[i];
        for (unsigned j=0;j<8;j++) crc=(crc>>1)^((crc&1)?0xedb88320u:0);
    }
    for (unsigned i=0;i<4;i++) frame[n+i]=~crc>>(8*i);
    if (index==6) frame[n]^=1;
    slot[0]=prefix+n+4;
    beacon_changes++;
    for (unsigned i=0;i<slot[0];i++) {
        beacon_changes+=slot[40+i]!=packet[i];
        slot[40+i]=packet[i];
    }
}

static bool wifi_present(void *ctx) {
    assert(ctx==&rx && rx.detached && rx.input_released && rx.retired && !rx.master);
    return true;
}
static const struct wifi_service_provider test_wifi={&rx,"BCM4360",wifi_present};
static void check_networks(void) {
    static struct srv_wifi_snapshot view;
    static const struct pro112_networks empty;
    assert(wifi_service_snapshot(0,&view)==SRV_WIFI_OK && !view.adapter_count);
    bool expect=beacon_batch && rx.detached && result.received && !STAGE("default");
    if (beacon_batch && result.received)
        assert(result.checked_frames==8 && result.beacons==8 && result.beacon_fcs==7);
    if (!expect) assert(!memcmp(&rx.networks,&empty,sizeof empty));
    uint64_t id=pro112_rx_publish(&rx,&test_wifi);
    assert(!!id==expect && !pro112_rx_publish(&rx,&test_wifi));
    assert(!memcmp(&rx.networks,&empty,sizeof empty));
    if (!id) return;
    assert(wifi_service_snapshot(id,&view)==SRV_WIFI_OK && view.owner==id);
    assert(view.count==3 && view.flags==SRV_WIFI_READY && view.selected==SRV_WIFI_NONE);
    const struct srv_wifi_row *r=view.row;
    assert(!strcmp(r[0].name,"Lab\\x00") && r[0].observations==2 &&
           r[0].flags==(SRV_WIFI_ROW_PRIVACY|SRV_WIFI_ROW_RSN));
    assert(!*r[1].name && r[1].observations==1 && r[1].flags==SRV_WIFI_ROW_HIDDEN);
    assert(!strcmp(r[2].name,"West") && r[2].observations==2 && r[2].flags==SRV_WIFI_ROW_CONFLICT);
    for (unsigned i=0;i<view.count;i++) assert(r[i].channel==rx.channel && !r[i].scan_dbm);
    struct srv_wifi_select select={SRV_WIFI_VERSION,sizeof select,id,view.generation,0,0};
    assert(wifi_service_select(&select)==SRV_WIFI_UNAVAILABLE);
    wifi_service_remove(id);
    assert(wifi_service_snapshot(id,&view)==SRV_WIFI_STALE && !view.count);
}
