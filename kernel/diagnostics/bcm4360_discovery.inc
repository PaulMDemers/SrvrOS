/* Private Air receive owner. Copy bounded observations, never DMA pointers.
 * Only the stopped, detached owner may publish to the Wi-Fi service. */
#include <srvros/wifi_service.h>
#include <srvros/mt76_rsn.h>

struct air_ap {
    uint8_t bssid[6],rsne[257];
    unsigned bytes;
    int rssi;
    bool psk,repeat;
};
static struct {
    struct wifi_observation rows[WIFI_OBSERVATION_MAX];
    struct air_ap ap[WIFI_OBSERVATION_MAX];
    struct srv_wifi_snapshot view;
} discovery;
static struct {
    unsigned decoded,rejected,count,visible,conflicts,rsn,psk,channels,low,high;
    unsigned stale,unlisted,excess,invalid;
    unsigned pages,first_low,first_high,first_psk;
    bool published,verified,removed;
} networks;

static bool bytes_equal(const uint8_t *a,const uint8_t *b,unsigned n) {
    for(unsigned i=0;i<n;i++)if(a[i]!=b[i])return false;
    return true;
}

static void record_ap(struct mt76_rx_beacon b,const uint8_t *rsne,unsigned bytes,int rssi) {
    unsigned i=0;
    while(i<networks.count && !bytes_equal(discovery.ap[i].bssid,b.bssid,6))i++;
    if(i>=WIFI_OBSERVATION_MAX) {
        networks.excess++;
        networks.rejected++;
        return;
    }
    networks.decoded++;
    struct wifi_observation *row=&discovery.rows[i];
    struct air_ap *ap=&discovery.ap[i];
    unsigned n=b.hidden?0:b.ssid_size;
    if(i==networks.count) {
        bool first=true;
        for(unsigned j=0;j<i;j++)if(discovery.rows[j].channel==b.channel)first=false;
        if(first)networks.channels++;
        if(b.channel<=14)networks.low++;else networks.high++;
        networks.count++;
        *row=(struct wifi_observation){.size=n,.channel=b.channel,.hidden=b.hidden,
            .privacy=b.privacy,.rsn=b.rsn_present,.wpa=b.wpa_present};
        for(unsigned j=0;j<n;j++)row->ssid[j]=b.ssid[j];
        for(unsigned j=0;j<6;j++)ap->bssid[j]=b.bssid[j];
        ap->rssi=rssi;
        ap->bytes=bytes;
        for(unsigned j=0;j<bytes;j++)ap->rsne[j]=rsne[j];
        struct mt76_rsn_profile security;
        ap->psk=b.privacy && !b.wpa_present && rsne &&
            mt76_rsn_psk_ccmp(rsne,bytes,&security)==MT76_RSN_OK;
    } else if(row->size!=n || !bytes_equal(row->ssid,b.ssid,n) || row->channel!=b.channel ||
              row->privacy!=b.privacy || row->rsn!=b.rsn_present || row->wpa!=b.wpa_present ||
              ap->bytes!=bytes || !bytes_equal(ap->rsne,rsne,bytes)) {
        row->conflict=true;
    }
    if(rssi>ap->rssi)ap->rssi=rssi;
    row->observations++;
}

/* Called only on an FCS-verified broadcast beacon, with FCS stripped.
 * The channel comes from GET_CHANNEL, never from an advertisement. */
static void observe_beacon(const uint8_t *frame,unsigned size,unsigned channel) {
    struct mt76_rx_beacon b;
    if(wifi_rx_beacon_frame(frame,size,channel,&b)!=MT76_RX_OK ||
       !bytes_equal(b.bssid,b.transmitter,6)) {
        networks.rejected++;
        return;
    }
    const uint8_t *rsne=NULL;
    unsigned bytes=0;
    /* The common decoder has already validated the entire element stream. */
    for(unsigned pos=36;pos<size;pos+=2+frame[pos+1]) {
        if(frame[pos]==48) {
            rsne=frame+pos;
            bytes=2+frame[pos+1];
            break;
        }
    }
    record_ap(b,rsne,bytes,-128);
}

/* Native STA v109 results use lengths rather than a fixed BSS stride.
 * Read unaligned fields explicitly. No pointer into the result list
 * remains in the service, even on a malformed later record. */
static unsigned scan16(const uint8_t *p) { return p[0]|((unsigned)p[1]<<8); }
static unsigned scan32(const uint8_t *p) { return scan16(p)|(scan16(p+2)<<16); }
static bool scan_row(const uint8_t *p,unsigned length,unsigned ch) {
    unsigned caps=scan16(p+16),n=p[18];
    unsigned offset=scan16(p+116),bytes=scan32(p+120);
    if(offset<128 || offset>length || bytes>length-offset ||
       (caps&3)!=1 || (p[8]&1) || n>32)return false;
    struct mt76_rx_beacon b={.channel=ch,.privacy=!!(caps&16),.ssid_size=n,.hidden=true};
    unsigned any=0;
    for(unsigned i=0;i<6;i++)any|=b.bssid[i]=p[8+i];
    if(!any)return false;
    for(unsigned i=0;i<n;i++) {
        b.ssid[i]=p[19+i];
        if(b.ssid[i])b.hidden=false;
    }
    const uint8_t *rsne=NULL;
    bool ssid=false,ds=false,ht=false;
    for(unsigned pos=offset;pos<offset+bytes;) {
        if(offset+bytes-pos<2)return false;
        unsigned id=p[pos],size=p[pos+1];
        if(size>offset+bytes-pos-2)return false;
        const uint8_t *ie=p+pos+2;
        if(id==0) {
            if(ssid || size!=n || !bytes_equal(ie,b.ssid,n))return false;
            ssid=true;
        } else if(id==3) {
            if(ds || size!=1 || ie[0]!=ch)return false;
            ds=true;
        } else if(id==61) {
            if(ht || size!=22 || ie[0]!=ch)return false;
            ht=true;
        } else if(id==48) {
            if(rsne || size<2 || scan16(ie)!=1)return false;
            b.rsn_present=true;
            rsne=p+pos;
        } else if(id==221 && size>=4 && scan32(ie)==0x01f25000) {
            b.wpa_present=true;
        }
        pos+=2+size;
    }
    if(!ssid)return false;
    int rssi=(int16_t)scan16(p+78);
    record_ap(b,rsne,rsne?2+rsne[1]:0,rssi<0 && rssi>=-127?rssi:-128);
    return true;
}

static bool decode_scan(const struct sta_scan *s) {
    if(!s->complete || s->version!=109 || s->bytes<12 || s->bytes>sizeof s->data)return false;
    unsigned pos=12;
    for(unsigned i=0;i<s->count;i++) {
        if(s->bytes-pos<128)return false;
        const uint8_t *p=(const uint8_t *)s->data+pos;
        unsigned length=scan32(p+4);
        if(scan32(p)!=109 || length<128 || length>s->bytes-pos)return false;
        unsigned ch=p[88]?p[88]:p[72];
        if(p[96]&2)networks.stale++;
        else if(!ch || ch>=197 || !s->allowed[ch])networks.unlisted++;
        else if(!scan_row(p,length,ch))networks.invalid++;
        pos+=length;
    }
    networks.rejected+=networks.stale+networks.unlisted+networks.invalid;
    return networks.count && networks.decoded+networks.rejected==s->count;
}

static bool discovery_present(void *ctx) {
    return ctx==&discovery && passed && retired && exposed && radio_result.received &&
        radio_result.fenced && radio_result.filter_restored && networks.count && identity(card);
}

static bool candidate(unsigned i) {
    return !discovery.rows[i].hidden && !discovery.rows[i].conflict && discovery.ap[i].psk;
}

/* Rank only the front page, after grouping every observation by BSSID.
 * Prefer distinct compatible names and stronger signals. Reserve the
 * last slot for the other band if it would otherwise be absent. */
static unsigned priority(unsigned i) {
    const struct wifi_observation *row=&discovery.rows[i];
    if(row->hidden || row->conflict)return 0;
    return (candidate(i)?2:1)+(discovery.ap[i].repeat?0:2);
}
static void rank_catalog(void) {
    unsigned bands=0;
    for(unsigned i=0;i<networks.count && i<SRV_WIFI_ROWS;i++) {
        unsigned best=networks.count;
        for(unsigned j=i;j<networks.count;j++) {
            unsigned band=discovery.rows[j].channel<=14?1:2;
            if(i+1==SRV_WIFI_ROWS && networks.low && networks.high && bands==band)continue;
            if(best==networks.count || priority(j)>priority(best) ||
               (priority(j)==priority(best) && discovery.ap[j].rssi>discovery.ap[best].rssi))best=j;
        }
        if(best!=i) {
            struct air_ap ap=discovery.ap[i];
            discovery.ap[i]=discovery.ap[best];
            discovery.ap[best]=ap;
            struct wifi_observation row=discovery.rows[i];
            discovery.rows[i]=discovery.rows[best];
            discovery.rows[best]=row;
        }
        const struct wifi_observation *r=&discovery.rows[i];
        bands|=r->channel<=14?1:2;
        for(unsigned j=i+1;j<networks.count;j++)
            if(r->size==discovery.rows[j].size && bytes_equal(r->ssid,discovery.rows[j].ssid,r->size))
                discovery.ap[j].repeat=true;
    }
}

static bool check_catalog(uint64_t id) {
    struct srv_wifi_snapshot *v=&discovery.view;
    unsigned seen=0;
    for(unsigned offset=0;offset<networks.count;offset+=SRV_WIFI_ROWS) {
        int status=offset?wifi_service_observation_page(id,offset,v):wifi_service_snapshot(id,v);
        unsigned count=networks.count-offset;
        if(count>SRV_WIFI_ROWS)count=SRV_WIFI_ROWS;
        if(!wifi_service_trial_ready(status,v,true) || v->owner!=id || v->generation!=1 ||
           v->count!=count || v->selected!=SRV_WIFI_NONE)return false;
        for(unsigned j=0;j<count;j++) {
            unsigned i=offset+j;
            const struct srv_wifi_row *r=&v->row[j];
            const struct wifi_observation *src=&discovery.rows[i];
            unsigned flags=(src->hidden?SRV_WIFI_ROW_HIDDEN:0)|(src->conflict?SRV_WIFI_ROW_CONFLICT:0)|
                (src->privacy?SRV_WIFI_ROW_PRIVACY:0)|(src->rsn?SRV_WIFI_ROW_RSN:0)|(src->wpa?SRV_WIFI_ROW_WPA:0);
            if(r->flags!=flags || r->index!=i || r->channel!=src->channel ||
               r->observations!=src->observations || !!r->name[0]==src->hidden)return false;
            seen+=r->observations;
            if(!src->hidden)networks.visible++;
            if(src->conflict)networks.conflicts++;
            if(src->rsn)networks.rsn++;
            if(candidate(i))networks.psk++;
            if(!offset) {
                if(src->channel<=14)networks.first_low++;else networks.first_high++;
                if(candidate(i))networks.first_psk++;
            }
        }
        networks.pages++;
    }
    return seen==networks.decoded && (!networks.low || networks.first_low) &&
        (!networks.high || networks.first_high);
}

/* Exercise the same first snapshot as Settings without starting userspace. */
static void discovery_trial(void) {
    const struct wifi_service_provider ops={&discovery,"Broadcom BCM4360",discovery_present};
    uint64_t id=0;
    if(discovery_present(&discovery) && networks.decoded+networks.rejected==(passive?scan.count:radio_result.beacon_fcs)) {
        if(passive)rank_catalog();
        id=wifi_service_publish_observations(&ops,discovery.rows,networks.count);
    }
    if(id) {
        networks.published=true;
        networks.verified=check_catalog(id);
        wifi_service_remove(id);
        struct srv_wifi_snapshot *v=&discovery.view;
        networks.removed=wifi_service_observation_page(id,(networks.pages?networks.pages-1:0)*SRV_WIFI_ROWS,v)
            ==SRV_WIFI_STALE && !v->owner && !v->count;
    }
    volatile uint8_t *data=(volatile uint8_t *)&discovery;
    for(unsigned i=0;i<sizeof discovery;i++)data[i]=0;
}
