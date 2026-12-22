#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <srvros/syscall_numbers.h>
_Static_assert(SYS_WIFI==169 && SYS_FILE_STREAM==168 && SYS_SESSION_SCOPE==163,"Wi-Fi respects stream and reserved signal ABI");
#include "../kernel/src/wifi_service.c"
static bool live[5]={true,true,true,true,true};
static unsigned owned_calls,deny,cases;
static bool present(void *p){return *(bool *)p;}
static bool owned(void *p,const struct mt76_scan_batch *b){assert(p && b);return ++owned_calls!=deny;}
static struct mt76_scan_batch batch(void){
    struct mt76_scan_batch b={.attempted=true,.complete=true,.visits=3,.inputs=1,.parsed=1,.count=1};
    b.row[0]=(struct mt76_scan_row){.channels=32,.advertisement={.bssid={2,1,2,3,4,5},.ssid={'a',0,'b'},.ssid_size=3,.channel=6,.interval=100,.observations=1,.beacon_seen=true,.privacy=true,.rsn=true}};return b;
}
static uint64_t publish(unsigned n,struct mt76_scan_batch *b){
    struct wifi_service_provider p={&live[n],"USB Wi-Fi",present};struct mt76_selection_io io={&live[n],owned};owned_calls=0;cases++;return wifi_service_publish(&p,b,&io);
}
static struct srv_wifi_select request(uint64_t id,uint64_t gen){return (struct srv_wifi_select){.version=1,.size=sizeof(struct srv_wifi_select),.owner=id,.generation=gen};}
int main(void){
    struct srv_wifi_snapshot out;struct mt76_scan_batch b=batch();
    _Static_assert(sizeof(struct srv_wifi_row)==148,"stable Wi-Fi row ABI");
    _Static_assert(sizeof out==3640,"stable Wi-Fi snapshot ABI");
    _Static_assert(sizeof(struct srv_wifi_select)==40,"stable choice ABI");
    assert(wifi_service_snapshot(0,&out)==0 && !out.owner && !out.count && out.selected==SRV_WIFI_NONE);
    assert(!wifi_service_trial_ready(0,&out,true)); /* No provider isn't an empty scan. */
    struct srv_wifi_snapshot gate={.version=1,.size=sizeof gate,.owner=1,.generation=1,
        .adapter_count=1,.flags=SRV_WIFI_READY,.selected=SRV_WIFI_NONE};
    assert(wifi_service_trial_ready(0,&gate,true) && !wifi_service_trial_ready(0,&gate,false));
    assert(!wifi_service_trial_ready(1,&gate,true) && !wifi_service_trial_ready(0,NULL,true));
    for(unsigned k=0;k<9;k++){
        struct srv_wifi_snapshot bad=gate;
        switch(k){case 0:bad.owner=0;break;case 1:bad.generation=0;break;case 2:bad.adapter_count=0;break;
        case 3:bad.adapter_count=5;break;case 4:bad.flags=0;break;case 5:bad.count=25;break;
        case 6:bad.selected=0;break;case 7:bad.version=2;break;case 8:bad.size--;break;}
        assert(!wifi_service_trial_ready(0,&bad,true));
    }
    gate.count=1;gate.row[0].flags=SRV_WIFI_ROW_HIDDEN;
    assert(wifi_service_trial_ready(0,&gate,true) && !wifi_service_trial_ready(0,&gate,false));
    gate.row[0].flags=SRV_WIFI_ROW_SELECTABLE;
    assert(wifi_service_trial_ready(0,&gate,true) && wifi_service_trial_ready(0,&gate,false));
    uint64_t ids[5];for(unsigned i=0;i<4;i++){ids[i]=publish(i,&b);assert(ids[i]);}
    assert(!publish(4,&b) && !publish(0,&b));
    for(unsigned i=0;i<4;i++){
        assert(wifi_service_snapshot(ids[i],&out)==0 && out.owner==ids[i] && out.adapter_count==4 && out.count==1 && out.generation==1);
        assert(out.next_owner==(i==3?0:ids[i+1]));assert(!strcmp(out.row[0].name,"a\\x00b"));
        struct srv_wifi_select q=request(ids[i],1);assert(wifi_service_select(&q)==0);
        assert(wifi_service_snapshot(ids[i],&out)==0 && out.selected==0);
        q.generation=0;assert(wifi_service_select(&q)==SRV_WIFI_STALE);
        q=request(ids[i],1);q.index=1;assert(wifi_service_select(&q)==SRV_WIFI_INVALID);
    }
    /* A disconnected owner cannot resurrect even if the same context is live
     * again with generation1 and the same row index. */
    live[0]=false;assert(wifi_service_snapshot(ids[0],&out)==SRV_WIFI_STALE && !out.owner && !out.count);
    live[0]=true;assert(wifi_service_snapshot(ids[0],&out)==SRV_WIFI_STALE);
    uint64_t again=publish(0,&b);assert(again>ids[3]);struct srv_wifi_select old=request(ids[0],1);assert(wifi_service_select(&old)==SRV_WIFI_STALE);
    const struct mt76_selection_io io={&live[0],owned};
    for(unsigned n=1;n<=2;n++){
        deny=n;owned_calls=0;assert(!wifi_service_refresh(again,&b,&io));
        assert(wifi_service_snapshot(again,&out)==0 && !out.count && !(out.flags&SRV_WIFI_READY) && out.selected==SRV_WIFI_NONE);
        struct srv_wifi_select q=request(again,out.generation);assert(wifi_service_select(&q)==SRV_WIFI_UNAVAILABLE);
    }
    deny=0;owned_calls=0;assert(wifi_service_refresh(again,&b,&io));
    assert(wifi_service_snapshot(again,&out)==0 && out.generation==4 && out.count==1);
    b.row[0].advertisement.hidden=true;b.row[0].advertisement.ssid_size=0;assert(wifi_service_refresh(again,&b,&io));
    struct srv_wifi_select q=request(again,5);assert(wifi_service_select(&q)==SRV_WIFI_HIDDEN);
    b=batch();b.row[0].advertisement.security_conflict=true;assert(wifi_service_refresh(again,&b,&io));q=request(again,6);assert(wifi_service_select(&q)==SRV_WIFI_CONFLICT);
    for(unsigned k=0;k<5;k++){
        q=request(again,6);switch(k){case 0:q.version=2;break;case 1:q.size--;break;case 2:q.reserved=1;break;case 3:q.owner=0;break;case 4:q.index=24;break;}
        assert(wifi_service_select(&q)==SRV_WIFI_INVALID);cases++;
    }
    assert(wifi_service_select(NULL)==SRV_WIFI_INVALID && wifi_service_snapshot(0,NULL)==SRV_WIFI_INVALID);
    assert(!wifi_service_refresh(again,&b,NULL));
    for(unsigned i=0;i<4;i++)wifi_service_remove(ids[i]);
    wifi_service_remove(again);
    assert(wifi_service_snapshot(0,&out)==0 && !out.owner && !out.adapter_count);
    struct wifi_service_counts stats;wifi_service_counts(&stats);
    assert(stats.published==5 && stats.selected==4 && stats.removed==5 && stats.stale>=5 && stats.refused>=5 && stats.reads);
    struct mt76_scan_batch empty={.attempted=true,.complete=true,.visits=3,.pending=3};
    uint64_t empty_owner=publish(0,&empty);assert(empty_owner);
    assert(wifi_service_snapshot(empty_owner,&out)==SRV_WIFI_OK && !out.count);
    assert(wifi_service_trial_ready(0,&out,true) && !wifi_service_trial_ready(0,&out,false));
    q=request(empty_owner,out.generation);assert(wifi_service_select(&q)==SRV_WIFI_INVALID);
    live[0]=false;assert(wifi_service_snapshot(empty_owner,&out)==SRV_WIFI_STALE);
    assert(!wifi_service_trial_ready(SRV_WIFI_STALE,&out,true));live[0]=true;
    assert(wifi_service_snapshot(empty_owner,&out)==SRV_WIFI_STALE);
    const struct wifi_service_provider retry_provider={&live[0],"Test Wi-Fi",present};
    uint64_t retry=wifi_service_publish_fixed(&retry_provider,1,10,(const uint8_t *)"Test",4,1);
    assert(retry);
    q=request(retry,1);
    struct wifi_service_command command;
    assert(wifi_service_request(SRV_WIFI_CONNECT,&q)==SRV_WIFI_OK && wifi_service_take(retry,&live[0],&command));
    assert(!wifi_service_retry_connection(retry,&live[0],&command,2));
    assert(wifi_service_finish(retry,&live[0],&command,false));
    struct wifi_service_command wrong=command;wrong.serial++;
    assert(!wifi_service_retry_connection(retry,&live[0],&wrong,2) &&
           !wifi_service_retry_connection(retry,&live[0],&command,3) &&
           wifi_service_request(SRV_WIFI_CONNECT,&q)==SRV_WIFI_UNAVAILABLE);
    assert(wifi_service_retry_connection(retry,&live[0],&command,2) &&
           wifi_service_snapshot(retry,&out)==SRV_WIFI_OK && (out.flags&SRV_WIFI_DISCONNECTED) &&
           wifi_service_request(SRV_WIFI_CONNECT,&q)==SRV_WIFI_STALE);
    assert(!wifi_service_retry_connection(retry,&live[0],&command,2));
    q.generation=2;
    assert(wifi_service_request(SRV_WIFI_CONNECT,&q)==SRV_WIFI_OK && wifi_service_take(retry,&live[0],&command));
    assert(wifi_service_finish(retry,&live[0],&command,false));
    wifi_service_seal_connection(retry,&live[0],false);
    assert(!wifi_service_retry_connection(retry,&live[0],&command,3));
    wifi_service_remove(retry);
    const struct wifi_service_provider fixed={&live[0],"BCM4331",present};
    const uint8_t ssid[]="Demers2.4";
    assert(!wifi_service_publish_fixed(&fixed,1,0,ssid,sizeof ssid-1,1));
    uint64_t station=wifi_service_publish_fixed(&fixed,1,10,ssid,sizeof ssid-1,1);
    assert(station && wifi_service_snapshot(station,&out)==SRV_WIFI_OK &&
        (out.flags&SRV_WIFI_CONTROL) && out.row[0].channel==10 && !strcmp(out.row[0].name,(const char *)ssid));
    q=request(station,1);
    struct wifi_service_command wifi;
    assert(wifi_service_request(SRV_WIFI_CONNECT,&q)==SRV_WIFI_OK);
    assert(wifi_service_take(station,&live[0],&wifi) && wifi.operation==SRV_WIFI_CONNECT);
    assert(wifi_service_finish(station,&live[0],&wifi,true));
    q.index=SRV_WIFI_NONE;
    assert(wifi_service_request(SRV_WIFI_DISCONNECT,&q)==SRV_WIFI_OK);
    assert(wifi_service_take(station,&live[0],&wifi) && wifi.operation==SRV_WIFI_DISCONNECT);
    assert(wifi_service_rearm_connection(station,&live[0],&wifi,2));
    q.index=0;
    assert(wifi_service_request(SRV_WIFI_CONNECT,&q)==SRV_WIFI_STALE);
    q.generation=2;
    assert(wifi_service_request(SRV_WIFI_CONNECT,&q)==SRV_WIFI_OK);
    wifi_service_remove(station);
    struct wifi_observation rows[2]={
        {.ssid={'a',0,'b'},.size=3,.channel=161,.observations=4,.privacy=true,.rsn=true},
        {.channel=161,.observations=2,.hidden=true,.conflict=true}};
    const struct wifi_service_provider passive={&live[0],"Broadcom BCM4360",present};
    assert(!wifi_service_publish_observations(&passive,rows,0));
    assert(!wifi_service_publish_observations(&passive,rows,WIFI_OBSERVATION_MAX+1));
    rows[1].size=1;
    assert(!wifi_service_publish_observations(&passive,rows,2));
    rows[1].size=0;
    rows[0].scan_dbm=-54;rows[1].scan_dbm=-128;
    uint64_t survey=wifi_service_publish_observations(&passive,rows,2);
    assert(survey && !wifi_service_publish_observations(&passive,rows,2));
    memset(rows,0,sizeof rows);
    assert(wifi_service_snapshot(survey,&out)==SRV_WIFI_OK && out.flags==SRV_WIFI_READY && out.count==2);
    assert(out.row[0].scan_dbm==-54 && !out.row[1].scan_dbm);
    assert(out.row[0].channel==161 && out.row[0].observations==4 && !strcmp(out.row[0].name,"a\\x00b"));
    assert(out.row[0].flags==(SRV_WIFI_ROW_PRIVACY|SRV_WIFI_ROW_RSN));
    assert(out.row[1].flags==(SRV_WIFI_ROW_HIDDEN|SRV_WIFI_ROW_CONFLICT) && !out.row[1].name[0]);
    q=request(survey,1);
    assert(wifi_service_select(&q)==SRV_WIFI_UNAVAILABLE && !wifi_service_refresh(survey,&b,&io));
    assert(wifi_service_request(SRV_WIFI_CONNECT,&q)==SRV_WIFI_UNAVAILABLE && !wifi_service_take(survey,&live[0],&wifi));
    live[0]=false;
    assert(wifi_service_snapshot(survey,&out)==SRV_WIFI_STALE && !out.count);
    live[0]=true;
    static struct wifi_observation dense[WIFI_OBSERVATION_MAX];
    for(unsigned i=0;i<WIFI_OBSERVATION_MAX;i++)
        dense[i]=(struct wifi_observation){.ssid={'x'},.size=1,.channel=6,.observations=i+1};
    dense[WIFI_OBSERVATION_MAX-1].channel=0;
    assert(!wifi_service_publish_observations(&passive,dense,WIFI_OBSERVATION_MAX));
    dense[WIFI_OBSERVATION_MAX-1].channel=149;
    uint64_t list=wifi_service_publish_observations(&passive,dense,WIFI_OBSERVATION_MAX);
    memset(dense,0,sizeof dense);
    assert(list && list!=survey && wifi_service_snapshot(list,&out)==0 && out.count==SRV_WIFI_ROWS);
    assert(wifi_service_observation_page(0,0,&out)==SRV_WIFI_INVALID && !out.owner);
    assert(wifi_service_observation_page(list,1,&out)==SRV_WIFI_INVALID && !out.count);
    unsigned offset=0;
    while(offset<WIFI_OBSERVATION_MAX){
        assert(wifi_service_observation_page(list,offset,&out)==0 && out.owner==list && out.generation==1);
        assert(out.count && out.count<=SRV_WIFI_ROWS);
        for(unsigned i=0;i<out.count;i++){
            assert(out.row[i].index==offset+i && out.row[i].observations==offset+i+1);
            assert(!strcmp(out.row[i].name,"x") && !out.row[i].flags);
        }
        offset+=out.count;
    }
    assert(offset==WIFI_OBSERVATION_MAX && out.row[out.count-1].channel==149);
    assert(wifi_service_observation_page(list,SRV_WIFI_ROWS*100,&out)==SRV_WIFI_INVALID && !out.count);
    wifi_service_remove(list);
    assert(wifi_service_observation_page(list,SRV_WIFI_ROWS,&out)==SRV_WIFI_STALE && !out.owner);
    struct wifi_observation personal_rows[2]={
        {.ssid="test1",.size=5,.channel=1,.observations=2,.privacy=true,.rsn=true},
        {.ssid="test2",.size=5,.channel=36,.observations=1,.privacy=true,.rsn=true}};
    assert(!wifi_service_publish_personal(&passive,personal_rows,SRV_WIFI_ROWS+1));
    personal_rows[1].wpa=true;
    assert(!wifi_service_publish_personal(&passive,personal_rows,2));
    personal_rows[1].wpa=false;
    uint64_t personal=wifi_service_publish_personal(&passive,personal_rows,2);
    assert(personal && !wifi_service_snapshot(personal,&out) && out.count==2 &&
           (out.flags&SRV_WIFI_PERSONAL) && !strcmp(out.row[1].name,"test2"));
    struct srv_wifi_join j={.select=request(personal,1),.length=8,.pass="12345678"},copy;
    assert(wifi_service_request(SRV_WIFI_CONNECT,&j.select)==SRV_WIFI_INVALID);
    j.select.index=2;
    assert(wifi_service_join(&j)==SRV_WIFI_INVALID);
    j.select.index=1;j.length=7;
    assert(wifi_service_join(&j)==SRV_WIFI_INVALID);
    j.length=8;j.pass[9]=1;
    assert(wifi_service_join(&j)==SRV_WIFI_INVALID);
    j.pass[9]=0;
    assert(!wifi_service_join(&j) && wifi_service_join(&j)==SRV_WIFI_BUSY);
    assert(!wifi_service_take(personal,passive.context,&command));
    assert(!wifi_service_take_join(personal,NULL,&command,&copy));
    assert(wifi_service_take_join(personal,passive.context,&command,&copy) && !memcmp(&j,&copy,sizeof j));
    assert(!memcmp(&find(personal)->join,&(struct srv_wifi_join){0},sizeof j));
    assert(!wifi_service_take_join(personal,passive.context,&command,&copy) && !copy.length);
    assert(wifi_service_finish(personal,passive.context,&command,true));
    assert(!wifi_service_snapshot(personal,&out) && out.selected==1 && (out.flags&SRV_WIFI_CONNECTED));
    q=request(personal,1);q.index=SRV_WIFI_NONE;
    assert(!wifi_service_request(SRV_WIFI_DISCONNECT,&q) && wifi_service_take(personal,passive.context,&command));
    assert(wifi_service_rearm_connection(personal,passive.context,&command,2));
    assert(wifi_service_join(&j)==SRV_WIFI_STALE);
    j.select.generation=2;
    assert(!wifi_service_join(&j));
    struct provider *pending=find(personal);
    wifi_service_remove(personal);
    assert(!memcmp(&pending->join,&(struct srv_wifi_join){0},sizeof j));
    personal_rows[0].scan_dbm=-64;personal_rows[1].scan_dbm=-48;
    personal=wifi_service_publish_personal(&passive,personal_rows,2);
    assert(wifi_service_profiles(personal,passive.context,3,4,3,1,false));
    assert(!wifi_service_snapshot(personal,&out) && (out.flags&SRV_WIFI_PROFILES));
    assert(!out.row[0].scan_dbm && out.row[1].scan_dbm==-48 && !out.row[1].link);
    assert((out.row[0].flags&SRV_WIFI_ROW_OFFLINE) && !out.row[0].channel &&
           !(out.row[0].flags&SRV_WIFI_ROW_SELECTABLE) && (out.row[1].flags&SRV_WIFI_ROW_SAVED));
    q=request(personal,3);q.index=0;
    assert(wifi_service_request(SRV_WIFI_CONNECT,&q)==SRV_WIFI_INVALID);
    q.index=1;
    assert(!wifi_service_request(SRV_WIFI_CONNECT,&q));
    assert(!wifi_service_take(personal,passive.context,&command));
    assert(wifi_service_take_join(personal,passive.context,&command,&copy) && !copy.length && command.serial==5);
    assert(wifi_service_finish(personal,passive.context,&command,false));
    assert(wifi_service_retry_connection(personal,passive.context,&command,4));
    assert(wifi_service_request(SRV_WIFI_FORGET,&q)==SRV_WIFI_STALE);
    q.generation=4;
    assert(!wifi_service_request(SRV_WIFI_FORGET,&q));
    assert(wifi_service_request(SRV_WIFI_CONNECT,&q)==SRV_WIFI_BUSY);
    unsigned op,index;
    assert(wifi_service_take_management(personal,passive.context,&op,&index) && op==SRV_WIFI_FORGET && index==1);
    assert(!wifi_service_take_management(personal,passive.context,&op,&index));
    wifi_service_remove(personal);
    personal=wifi_service_publish_personal(&passive,personal_rows,2);
    assert(wifi_service_profiles(personal,passive.context,3,4,3,1,false));
    q=request(personal,3);q.index=1;
    assert(!wifi_service_request(SRV_WIFI_CONNECT,&q));
    assert(wifi_service_take_join(personal,passive.context,&command,&copy));
    assert(wifi_service_finish(personal,passive.context,&command,true));
    wifi_service_link(personal,passive.context,3,SRV_WIFI_LINK_RECENT);
    wifi_service_link(personal,passive.context,2,SRV_WIFI_LINK_QUIET);
    wifi_service_link(personal,NULL,3,SRV_WIFI_LINK_QUIET);
    assert(!wifi_service_snapshot(personal,&out) && !out.row[0].link && out.row[1].link==SRV_WIFI_LINK_RECENT);
    wifi_service_link(personal,passive.context,3,SRV_WIFI_LINK_QUIET);
    assert(!wifi_service_snapshot(personal,&out) && out.row[1].link==SRV_WIFI_LINK_QUIET);
    wifi_service_remove(personal);
    personal=wifi_service_publish_personal(&passive,personal_rows,0);
    assert(wifi_service_profiles(personal,passive.context,1,0,0,0,false));
    q=request(personal,1);q.index=SRV_WIFI_NONE;
    assert(!wifi_service_request(SRV_WIFI_RESCAN,&q));
    assert(wifi_service_take_management(personal,passive.context,&op,&index) && op==SRV_WIFI_RESCAN);
    wifi_service_remove(personal);
    counts.selected=UINT64_MAX;increment(&counts.selected);assert(counts.selected==UINT64_MAX);
    serial=UINT64_MAX;assert(!publish(0,&b));
    puts("wifi-service: PASS four adapters,exact owner/generation selection,disconnected identity retirement,refresh proof failures,hidden/conflict/ABI refusals and owner exhaustion");
}
