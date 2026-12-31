/* Attended Pro11,2 RAM test. Use the same saved row for one AC cycle.
 * The service advances the generation exactly once on disconnect. */
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <srvros/wifi_abi.h>

struct radio_check {
    enum { RADIO_OFF, RADIO_WAIT, RADIO_ARMED, RADIO_LEAVING, RADIO_PARKED,
           RADIO_JOINING, RADIO_DONE, RADIO_FAILED } phase;
    uint32_t index;
    uint64_t owner,generation,deadline;
};

static void radio_check_step(struct radio_check *c,const struct srv_wifi_snapshot *v,
                             bool ping_ok,int ac,uint64_t now) {
    if(c->phase==RADIO_OFF || c->phase>=RADIO_DONE)return;
    if(c->phase==RADIO_WAIT && !ping_ok)return;
    if(!v || !v->owner || !v->generation || v->count>SRV_WIFI_ROWS ||
       strcmp(v->adapter,"Broadcom BCM4360") || !(v->flags&SRV_WIFI_PROFILES) ||
       (v->flags&(SRV_WIFI_SCANNING|SRV_WIFI_REFRESH_PENDING|SRV_WIFI_FAILED|SRV_WIFI_CLOSED)))
        goto failed;
    if(c->phase==RADIO_WAIT) {
        if(ac<0)return;
        if(!ac || v->generation==UINT64_MAX || !(v->flags&SRV_WIFI_CONNECTED) ||
           v->selected>=v->count || !(v->row[v->selected].flags&SRV_WIFI_ROW_SAVED))goto failed;
        c->index=v->selected;
        c->owner=v->owner;
        c->generation=v->generation;
        c->deadline=now+90000000;
        c->phase=RADIO_ARMED;
        return;
    }
    if(v->owner!=c->owner || c->index>=v->count ||
       !(v->row[c->index].flags&SRV_WIFI_ROW_SAVED))goto failed;
    struct srv_wifi_select request={.version=SRV_WIFI_VERSION,.size=sizeof request,
        .owner=c->owner,.generation=v->generation,.index=SRV_WIFI_NONE};
    if(c->phase==RADIO_ARMED) {
        if(now>=c->deadline || v->generation!=c->generation ||
           !(v->flags&SRV_WIFI_CONNECTED) || v->selected!=c->index)goto failed;
        if(ac!=0)return;
        if(srv_wifi_disconnect(&request)!=SRV_WIFI_OK)goto failed;
        c->deadline=now+180000000;
        c->phase=RADIO_LEAVING;
        return;
    }
    if(c->phase==RADIO_LEAVING && (v->flags&SRV_WIFI_DISCONNECTING))return;
    if(v->generation!=c->generation+1)goto failed;
    if(c->phase==RADIO_JOINING) {
        if(v->selected!=c->index)goto failed;
        if(v->flags&SRV_WIFI_CONNECTING)return;
        if(!(v->flags&SRV_WIFI_CONNECTED))goto failed;
        c->phase=RADIO_DONE;
        return;
    }
    if(!(v->flags&SRV_WIFI_DISCONNECTED) || v->selected!=SRV_WIFI_NONE ||
       !(v->row[c->index].flags&SRV_WIFI_ROW_SELECTABLE))goto failed;
    c->phase=RADIO_PARKED;
    if(ac!=1 && now<c->deadline)return;
    request.index=c->index;
    if(srv_wifi_connect(&request)!=SRV_WIFI_OK)goto failed;
    c->phase=RADIO_JOINING;
    return;
failed:
    c->phase=RADIO_FAILED;
}
