/* Private Air receive owner. Copy bounded observations, never DMA pointers.
 * Only the stopped, detached owner may publish to the Wi-Fi service. */
#include <srvros/wifi_service.h>
#include <srvros/mt76_rsn.h>

struct air_ap {
    uint8_t bssid[6],rsne[257];
    unsigned bytes;
    bool psk;
};
static struct {
    struct wifi_observation rows[SRV_WIFI_ROWS];
    struct air_ap ap[SRV_WIFI_ROWS];
    struct srv_wifi_snapshot view;
} discovery;
static struct {
    unsigned decoded,rejected,count,visible,conflicts,rsn,psk;
    bool published,verified,removed;
} networks;

static bool bytes_equal(const uint8_t *a,const uint8_t *b,unsigned n) {
    for(unsigned i=0;i<n;i++)if(a[i]!=b[i])return false;
    return true;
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
    unsigned i=0;
    while(i<networks.count && !bytes_equal(discovery.ap[i].bssid,b.bssid,6))i++;
    if(i>=SRV_WIFI_ROWS) {
        networks.rejected++;
        return;
    }
    networks.decoded++;
    struct wifi_observation *row=&discovery.rows[i];
    struct air_ap *ap=&discovery.ap[i];
    unsigned n=b.hidden?0:b.ssid_size;
    if(i==networks.count) {
        networks.count++;
        *row=(struct wifi_observation){.size=n,.channel=b.channel,.hidden=b.hidden,
            .privacy=b.privacy,.rsn=b.rsn_present,.wpa=b.wpa_present};
        for(unsigned j=0;j<n;j++)row->ssid[j]=b.ssid[j];
        for(unsigned j=0;j<6;j++)ap->bssid[j]=b.bssid[j];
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
    row->observations++;
}

static bool discovery_present(void *ctx) {
    return ctx==&discovery && passed && retired && exposed && radio_result.received &&
        radio_result.fenced && radio_result.filter_restored && networks.count && identity(card);
}

/* Exercise the same snapshot as Settings, without starting userspace,
 * implicitly choosing a network or advertising connection support. */
static void discovery_trial(void) {
    const struct wifi_service_provider ops={&discovery,"Broadcom BCM4360",discovery_present};
    uint64_t id=0;
    if(discovery_present(&discovery) && networks.decoded+networks.rejected==radio_result.beacon_fcs)
        id=wifi_service_publish_observations(&ops,discovery.rows,networks.count);
    if(id) {
        networks.published=true;
        struct srv_wifi_snapshot *v=&discovery.view;
        int status=wifi_service_snapshot(id,v);
        bool ok=wifi_service_trial_ready(status,v,true) && v->owner==id &&
            v->count==networks.count && v->selected==SRV_WIFI_NONE;
        unsigned seen=0;
        for(unsigned i=0;ok && i<v->count;i++) {
            const struct srv_wifi_row *r=&v->row[i];
            const struct wifi_observation *src=&discovery.rows[i];
            unsigned flags=(src->hidden?SRV_WIFI_ROW_HIDDEN:0)|(src->conflict?SRV_WIFI_ROW_CONFLICT:0)|
                (src->privacy?SRV_WIFI_ROW_PRIVACY:0)|(src->rsn?SRV_WIFI_ROW_RSN:0)|(src->wpa?SRV_WIFI_ROW_WPA:0);
            ok=r->flags==flags && r->index==i && r->channel==src->channel &&
                r->observations==src->observations && !!r->name[0]!=src->hidden;
            seen+=r->observations;
            if(!src->hidden)networks.visible++;
            if(src->conflict)networks.conflicts++;
            if(src->rsn)networks.rsn++;
            if(!src->hidden && !src->conflict && discovery.ap[i].psk)networks.psk++;
        }
        networks.verified=ok && seen==networks.decoded;
        wifi_service_remove(id);
        networks.removed=wifi_service_snapshot(id,v)==SRV_WIFI_STALE && !v->owner && !v->count;
    }
    volatile uint8_t *data=(volatile uint8_t *)&discovery;
    for(unsigned i=0;i<sizeof discovery;i++)data[i]=0;
}
