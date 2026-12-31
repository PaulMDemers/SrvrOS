#include <assert.h>
#include <srvros/wifi_abi.h>

static unsigned leaves,joins;
static long srv_wifi_disconnect(const struct srv_wifi_select *r) {
    assert(r->owner==4 && r->generation==7 && r->index==SRV_WIFI_NONE);
    leaves++;
    return SRV_WIFI_OK;
}
static long srv_wifi_connect(const struct srv_wifi_select *r) {
    assert(r->owner==4 && r->generation==8 && r->index==1);
    joins++;
    return SRV_WIFI_OK;
}
#include "../userspace/deskd/radio_check.h"

int main(void) {
    const struct srv_wifi_snapshot up={.adapter="Broadcom BCM4360",.owner=4,
        .generation=7,.count=2,.selected=1,.flags=SRV_WIFI_PROFILES|SRV_WIFI_CONNECTED,
        .row={[1]={.flags=SRV_WIFI_ROW_SELECTABLE|SRV_WIFI_ROW_SAVED}}};
    struct srv_wifi_snapshot down=up;
    down.flags=SRV_WIFI_PROFILES|SRV_WIFI_DISCONNECTED;
    down.generation++;
    down.selected=SRV_WIFI_NONE;
    struct radio_check c={0};
    radio_check_step(&c,&up,true,1,0);
    assert(c.phase==RADIO_OFF);
    c.phase=RADIO_WAIT;
    radio_check_step(&c,&up,false,1,0);
    assert(c.phase==RADIO_WAIT);
    struct srv_wifi_snapshot v=up;
    v.row[1].flags=0;
    struct radio_check trial=c;
    radio_check_step(&trial,&v,true,1,0);
    assert(trial.phase==RADIO_FAILED);
    radio_check_step(&c,&up,true,1,0);
    assert(c.phase==RADIO_ARMED);
    trial=c;
    radio_check_step(&trial,&up,true,0,91000000);
    assert(trial.phase==RADIO_FAILED);
    radio_check_step(&c,&up,true,-1,1);
    assert(!leaves && !joins);
    radio_check_step(&c,&up,true,0,2);
    v=up;
    v.flags=SRV_WIFI_PROFILES|SRV_WIFI_DISCONNECTING;
    radio_check_step(&c,&v,true,0,3);
    assert(c.phase==RADIO_LEAVING && leaves==1);
    radio_check_step(&c,&down,true,0,4);
    assert(c.phase==RADIO_PARKED && !joins);
    trial=c;
    v=down;
    v.generation++;
    radio_check_step(&trial,&v,true,1,5);
    assert(trial.phase==RADIO_FAILED && !joins);
    trial=c;
    radio_check_step(&trial,&down,true,0,180000002);
    assert(trial.phase==RADIO_JOINING && joins==1);
    radio_check_step(&c,&down,true,1,6);
    v=up;
    v.generation++;
    v.flags=SRV_WIFI_PROFILES|SRV_WIFI_CONNECTING;
    radio_check_step(&c,&v,true,1,7);
    assert(c.phase==RADIO_JOINING && joins==2);
    v.flags=up.flags;
    radio_check_step(&c,&v,true,1,8);
    radio_check_step(&c,&v,true,0,9);
    assert(c.phase==RADIO_DONE && leaves==1 && joins==2);
}
