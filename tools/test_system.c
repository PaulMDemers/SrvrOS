#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <srvros/wifi_service.h>
#include <srvros/mt76_peer5.h>
#include "../userspace/apps/desktools/system.c"
static bool wifi_live[2]={true,true};
static uint64_t wifi_owner[2];
static unsigned wifi_selects;
static bool wifi_race;
static int wifi_bad;
static struct mt76_scan_batch wifi_batch(void){
    struct mt76_scan_batch b={.attempted=true,.complete=true,.visits=3,.inputs=3,.parsed=3,.count=3};
    for(unsigned i=0;i<3;i++)b.row[i]=(struct mt76_scan_row){.channels=1,.advertisement={.bssid={2,0,0,0,0,i+1},.ssid={'A',0,'B'},.ssid_size=3,.channel=1,.interval=100,.observations=1,.privacy=true,.rsn=true,.beacon_seen=true}};
    b.row[1].advertisement.hidden=true;b.row[1].advertisement.ssid_size=0;
    b.row[2].advertisement.security_conflict=true;return b;
}
static bool wifi_present(void *c){return *(bool *)c;}
static bool wifi_owned(void *c,const struct mt76_scan_batch *b){assert(c && b);return true;}
long srv_wifi_snapshot(uint64_t owner,struct srv_wifi_snapshot *out){
    int result=wifi_service_snapshot(owner,out);
    if(wifi_bad==1)out->version=99;
    if(wifi_bad==2)out->count=25;
    if(wifi_bad==3 && out->count)memset(out->row[0].name,'x',129);
    if(wifi_bad==4 && out->count)out->row[0].flags|=SRV_WIFI_ROW_CONFLICT|SRV_WIFI_ROW_SELECTABLE;
    if(wifi_bad==5 && out->count)out->row[0].channel=0;
    if(wifi_bad==6 && out->count)out->row[0].channel=197;
    if(wifi_bad==7)out->flags|=SRV_WIFI_READY;
    if(wifi_bad==8)out->generation=1;
    return result;
}
long srv_wifi_select(const struct srv_wifi_select *request){
    wifi_selects++;
    if(wifi_race){struct mt76_scan_batch b=wifi_batch();const struct mt76_selection_io io={&wifi_live[0],wifi_owned};assert(wifi_service_refresh(wifi_owner[0],&b,&io));wifi_race=false;}
    return wifi_service_select(request);
}
long srv_wifi_join_save(const struct srv_wifi_join *j){return wifi_service_join_save(j);}
long srv_wifi_rescan(const struct srv_wifi_select *r){return wifi_service_request(SRV_WIFI_RESCAN,r);}
long srv_wifi_forget(const struct srv_wifi_select *r){return wifi_service_request(SRV_WIFI_FORGET,r);}
long srv_wifi_join(const struct srv_wifi_join *j){return wifi_service_join(j);}
long srv_wifi_connect(const struct srv_wifi_select *request){
    return wifi_service_request(SRV_WIFI_CONNECT,request);
}
long srv_wifi_disconnect(const struct srv_wifi_select *request){
    return wifi_service_request(SRV_WIFI_DISCONNECT,request);
}
static uint64_t ticks=500;
static int phase,reads,net_phase,net_reads,device_phase,thermal_phase,smc_phase;
long srv_monotonic_us(void) { return 5000000; }
static int battery_phase;
static int control_available,control_requests;
static struct srv_battery_control current_control={.version=SRV_BATTERY_CONTROL_VERSION,.size=sizeof(struct srv_battery_control)};
long srv_battery_control(unsigned op,uint64_t epoch,struct srv_battery_control *out) {
    assert(epoch==0);
    current_control.available=control_available;
    if(op) { assert(control_available);control_requests++;current_control.pending=op;current_control.serial++; }
    *out=current_control;return 0;
}
long srv_battery_status(struct srv_battery_status *s) {
    *s=(struct srv_battery_status){.version=SRV_BATTERY_VERSION,.size=sizeof(*s),.state=SRV_BATTERY_DISABLED};
    if(battery_phase) { s->state=SRV_BATTERY_ACTIVE;s->flags=SRV_BATTERY_VALID|(battery_phase==1?SRV_BATTERY_FRESH:SRV_BATTERY_STALE);
        s->valid=SRV_BATTERY_SOC_VALID|SRV_BATTERY_CURRENT_VALID;s->soc=74;s->current_ua=-200000; }
    return 0;
}
long srv_thermal_status(struct srv_thermal_status *s) {
    *s=(struct srv_thermal_status){.version=1,.state=SRV_THERMAL_UNAVAILABLE};
    if(thermal_phase==1 || thermal_phase==2) *s=(struct srv_thermal_status){.version=1,.state=SRV_THERMAL_ACTIVE,.flags=19,.core_mc=65000,.package_mc=70000,.target_mc=105000,.sampled_us=thermal_phase==1?4500000:1000000,.samples=5};
    if(thermal_phase==3) s->version=99;
    return 0;
}
long srv_device_list(unsigned kind,uint64_t index,struct srv_device_info *out) {
    if(device_phase==1) return -1;
    if(index) return 0;
    *out=(struct srv_device_info){.version=SRV_DEVICE_VERSION,.size=sizeof(*out),.bus_kind=kind,
        .vendor_id=kind==SRV_DEVICE_PCI?0x8086:0x05ac,.product_id=kind==SRV_DEVICE_PCI?0x9ca0:0x0291,
        .class_code=kind==SRV_DEVICE_PCI?4:3,.subclass=3,.port=5,.device=1,
        .flags=SRV_DEVICE_PRESENT|(kind==SRV_DEVICE_USB?(SRV_DEVICE_KEYBOARD|SRV_DEVICE_TRACKPAD):0)};
    if(device_phase==2) out->version=99;
    if(device_phase==3 && kind==SRV_DEVICE_USB) out->flags=SRV_DEVICE_PRESENT|SRV_DEVICE_NETWORK;
    return 1;
}
long srv_ticks(void) { return ticks; }
void srv_puts(const char *s) { (void)s; }
long srv_proc_list(uint64_t index,struct srv_process_info *p) {
    reads++;
    if(phase==2) return -1;
    if(index>=(phase?2u:3u)) return 0;
    unsigned ids[]={9,2,33};const char *names[]={"zeta","Alpha","beta"};
    *p=(struct srv_process_info){.pid=ids[index],.parent_pid=1,.user_mapped_bytes=(3-index)*4096};
    strcpy(p->name,names[index]);strcpy(p->state,index?"background":"foreground");return index+1;
}
long srv_meminfo(struct srv_meminfo *m) { *m=(struct srv_meminfo){.total_bytes=512*1048576,.free_bytes=300*1048576,.used_bytes=212*1048576};return 0; }
long srv_net_status_info(struct srv_net_status_info *n) {
    net_reads++;
    if(net_phase==1) return -1;
    *n=(struct srv_net_status_info){.abi_version=SRV_NET_ABI_VERSION,.struct_size=sizeof(*n),
        .initialized=net_phase!=2,.worker_started=1,.dhcp_configured=1,.local_ip=0x0a00020f,.router_ip=0x0a000202,.dns_ip=0x0a000203,
        .rx_frames=123,.tx_frames=456,.tcp_connection_count=2,.listener_count=3,.udp_socket_count=4,.local_mac={0x52,0x54,0,0x12,0x34,0x56}};
    if(net_phase==3) n->struct_size=16;
    if(net_phase>=4) n->link_flags=SRV_NET_LINK_KNOWN;
    if(net_phase==5) { n->link_flags|=SRV_NET_LINK_UP|SRV_NET_LINK_FULL_DUPLEX|SRV_NET_LINK_DUPLEX_KNOWN;n->link_speed_mbps=1000; }
    n->adapter_count=2;
    n->adapters[0]=(struct srv_net_adapter_info){.id=1,.flags=SRV_NET_ADAPTER_ACTIVE,.link_flags=SRV_NET_LINK_KNOWN|SRV_NET_LINK_UP,.link_speed_mbps=1000,.mac={2,0,0,0,0,1},.driver="e1000"};
    n->adapters[1]=(struct srv_net_adapter_info){.id=2,.link_flags=SRV_NET_LINK_KNOWN,.mac={2,0,0,0,0,2},.driver="usb-ecm"};
    return 0;
}
void tool_status(struct tool *t,const char *text) { snprintf(t->status,sizeof(t->status),"%s",text);t->window.dirty=1; }
static int launched;
void tool_launch(struct tool *t,int application,const char *path) {
    (void)t;assert((application==DESK_APP_NETWORK || application==DESK_APP_SETTINGS) && !*path);
    launched=application;
}
static void wifi_render_fixture(struct tool *t){
    const char *path=getenv("SRV_SYSTEM_WIFI_PPM");if(!path)return;
    static uint32_t pixels[760*500];struct desk_canvas c;
    assert(!desk_canvas_init(&c,pixels,760,500,760));
    desk_fill(&c,(struct desk_rect){0,0,760,500},desk_theme_quiet.surface);
    desk_ui_draw(&c,&t->ui,&desk_theme_quiet);tool_system_draw(t,&c);
    FILE *f=fopen(path,"wb");assert(f);fprintf(f,"P6\n760 500\n255\n");
    for(unsigned i=0;i<760*500;i++){fputc(pixels[i]>>16&255,f);fputc(pixels[i]>>8&255,f);fputc(pixels[i]&255,f);}assert(!fclose(f));
}
static struct tool t;
static void settings_click(struct tool *w,struct desk_rect target,unsigned id) {
    struct desk_widget_event e={.type=DESK_WIDGET_POINTER,.x=target.x+12,.y=target.y+10,.pressed=1,.down=1};
    struct desk_action a=desk_ui_pointer(&w->ui,e,5000000);
    assert(a.id==id && !(a.flags&DESK_WIDGET_ACTIVATED));
    tool_wifi_action(w,a);
    /* The Settings poll may refresh the snapshot between down and up. */
    tool_wifi_refresh(w);
    e.pressed=e.down=0;
    a=desk_ui_pointer(&w->ui,e,5050000);
    assert(a.id==id && (id==SYSTEM_WIFI_TABLE || (a.flags&DESK_WIDGET_ACTIVATED)));
    tool_wifi_action(w,a);
}
static void test_settings_scan(int width,int height) {
    static struct tool w;
    static uint32_t pixels[760*500],before[760*500];
    struct desk_canvas c;
    memset(&w,0,sizeof w);
    w.settings_wifi=1;w.window.width=width;w.window.height=height;
    bool live=true;
    const struct wifi_service_provider provider={&live,"Test adapter",wifi_present};
    uint64_t scanning=wifi_service_publish_scanning(&provider);
    assert(scanning && !wifi_service_publish_scanning(&provider));
    desk_ui_init(&w.ui);tool_wifi_init(&w);desk_ui_layout_changed(&w.ui);
    assert(w.wifi_valid && w.wifi.owner==scanning && w.wifi.flags==SRV_WIFI_SCANNING);
    assert(!w.wifi.count && !w.wifi.generation && !w.buttons[5].enabled && !w.buttons[7].enabled);
    struct srv_wifi_select stale={SRV_WIFI_VERSION,sizeof stale,scanning,1,0,0};
    assert(wifi_service_request(SRV_WIFI_CONNECT,&stale)==SRV_WIFI_STALE);
    assert(wifi_service_select(&stale)==SRV_WIFI_UNAVAILABLE);
    assert(!wifi_service_refresh(scanning,NULL,NULL));
    for(wifi_bad=7;wifi_bad<=8;wifi_bad++){tool_wifi_refresh(&w);assert(!w.wifi_valid);}
    wifi_bad=0;
    assert(!desk_canvas_init(&c,pixels,width,height,width));
    memset(pixels,0,sizeof pixels);
    tool_wifi_tick(&w,1000000);
    tool_wifi_draw(&w,&c);
    memcpy(before,pixels,sizeof pixels);
    w.window.dirty=0;
    tool_wifi_tick(&w,1249999);
    assert(!w.window.dirty);
    tool_wifi_tick(&w,1250000);
    assert(w.window.dirty);
    memset(pixels,0,sizeof pixels);
    tool_wifi_draw(&w,&c);
    assert(w.wifi_scan_draws==2 && memcmp(pixels,before,(size_t)width*height*4));
    wifi_service_remove(scanning);
    uint64_t owner=wifi_service_publish_fixed(&provider,1,161,(const uint8_t *)"Test",4,1);
    assert(owner && owner!=scanning);
    tool_wifi_tick(&w,1500000);
    assert(w.wifi_valid && w.wifi.owner==owner && w.wifi.count==1 && !w.buttons[7].enabled);
    assert(wifi_service_request(SRV_WIFI_CONNECT,&stale)==SRV_WIFI_STALE);
    wifi_service_remove(owner);
    struct wifi_observation rows[]={
        {.size=1,.ssid="A",.observations=1,.channel=6,.privacy=true,.rsn=true},
        {.size=1,.ssid="B",.observations=1,.channel=36,.scan_dbm=-57,.privacy=true,.rsn=true}};
    owner=wifi_service_publish_personal(&provider,rows,2);
    tool_wifi_refresh(&w);
    assert(owner && w.wifi_valid && w.wifi.count==2);
    assert(!strcmp(w.wifi_rows[0].cells[1],"6") && !strcmp(w.wifi_rows[1].cells[1],"36 / -57"));
    desk_list_select(&w.wifi_table.body,1);
    tool_wifi_action(&w,(struct desk_action){SYSTEM_WIFI_TABLE,DESK_WIDGET_CHANGED});
    const struct desk_action connect={SYSTEM_WIFI_CONNECT,DESK_WIDGET_ACTIVATED};
    tool_wifi_action(&w,connect);
    struct srv_key_event k={.flags=SRV_KEY_DOWN_EVENT,.codepoint='x'};
    assert(tool_wifi_key(&w,&k) && w.wifi_join.length==1);
    for(int i=1;i<=63;i++)assert(tool_wifi_key(&w,&k));
    k.usage=SRV_KEY_ENTER;
    assert(tool_wifi_key(&w,&k) && w.wifi_overflow && w.wifi_join.length==63);
    k.usage=SRV_KEY_BACKSPACE;
    assert(tool_wifi_key(&w,&k) && !w.wifi_overflow && w.wifi_join.length==63);
    k.usage=0;
    tool_wifi_cancel(&w);
    assert(!memcmp(&w.wifi_join,&(struct srv_wifi_join){0},sizeof w.wifi_join));
    tool_wifi_action(&w,connect);
    for(int i=0;i<8;i++)assert(tool_wifi_key(&w,&k));
    tool_wifi_draw(&w,&c);
    tool_wifi_refresh(&w);
    k.usage=SRV_KEY_ENTER;
    assert(tool_wifi_key(&w,&k) && !w.wifi_join.length && (w.wifi.flags&SRV_WIFI_CONNECTING));
    assert(!strcmp(w.wifi_rows[0].cells[3],"Available") && !strcmp(w.wifi_rows[1].cells[3],"Connecting"));
    struct wifi_service_command cmd;
    struct srv_wifi_join j;
    assert(wifi_service_take_join(owner,&live,&cmd,&j) && j.select.index==1 && j.length==8);
    wifi_service_remove(owner);
    owner=wifi_service_publish_personal(&provider,rows,2);
    assert(wifi_service_profiles(owner,&live,1,0,1,1,false));
    tool_wifi_refresh(&w);
    desk_list_select(&w.wifi_table.body,0);
    tool_wifi_layout(&w);
    assert(w.wifi_valid && !w.buttons[7].enabled && w.buttons[9].enabled && w.buttons[10].enabled);
    assert(!strcmp(w.wifi_rows[0].cells[3],"Out of range"));
    tool_wifi_draw(&w,&c);
    desk_list_select(&w.wifi_table.body,1);
    tool_wifi_layout(&w);
    assert(w.buttons[11].enabled && !w.buttons[8].enabled);
    desk_ui_window_focus(&w.ui,1);
    settings_click(&w,w.buttons[11].frame,SYSTEM_WIFI_SAVE);
    assert(w.wifi_save && !w.buttons[11].enabled && w.wifi_join.select.owner==owner);
    k.usage=SRV_KEY_ESCAPE;
    assert(tool_wifi_key(&w,&k) && !w.wifi_save && !w.wifi_join.select.owner);
    settings_click(&w,w.buttons[7].frame,SYSTEM_WIFI_CONNECT);
    assert(!w.wifi_save);
    k.usage=0;
    for(int i=0;i<8;i++)assert(tool_wifi_key(&w,&k));
    assert(w.buttons[11].enabled && !w.buttons[9].enabled);
    settings_click(&w,w.buttons[11].frame,SYSTEM_WIFI_SAVE);
    assert(wifi_service_take_join(owner,&live,&cmd,&j) && j.length==8 && wifi_service_remember(owner,&live));
    wifi_service_remove(owner);
    owner=wifi_service_publish_personal(&provider,rows,2);
    assert(wifi_service_profiles(owner,&live,1,0,0,0,false));
    tool_wifi_refresh(&w);
    settings_click(&w,w.wifi_table.body.frame,SYSTEM_WIFI_TABLE);
    settings_click(&w,w.buttons[11].frame,SYSTEM_WIFI_SAVE);
    assert(w.wifi_save);
    for(int i=0;i<8;i++)assert(tool_wifi_key(&w,&k));
    tool_wifi_refresh(&w);
    tool_wifi_draw(&w,&c);
    k.usage=SRV_KEY_ENTER;
    assert(tool_wifi_key(&w,&k) && !w.wifi_save);
    assert(wifi_service_take_join(owner,&live,&cmd,&j) && j.length==8 && wifi_service_remember(owner,&live));
    assert(!w.wifi_join.select.owner && !w.wifi_join.length);
    wifi_service_remove(owner);
    owner=wifi_service_publish_personal(&provider,rows,0);
    assert(wifi_service_profiles(owner,&live,1,0,0,0,false));
    tool_wifi_refresh(&w);
    assert(w.wifi_valid && w.buttons[9].enabled);
    tool_wifi_action(&w,(struct desk_action){SYSTEM_WIFI_RESCAN,DESK_WIDGET_ACTIVATED});
    unsigned op,index;
    assert(!w.buttons[9].enabled && wifi_service_take_management(owner,&live,&op,&index) && op==SRV_WIFI_RESCAN);
    wifi_service_remove(owner);
}
static void test_settings_reconnect(int width,int height) {
    static struct tool w;
    memset(&w,0,sizeof w);
    w.settings_wifi=1;w.window.width=width;w.window.height=height;
    bool managed=true;
    const struct wifi_service_provider provider={&managed,"Edimax",wifi_present};
    const struct mt76_peer5 peer={.complete=true,.generation=1,.observations=2,.peer={.channel=161,.ssid="Test",.ssid_size=4}};
    uint64_t owner=wifi_service_publish_connection(&provider,&peer,NULL);
    assert(owner);
    desk_ui_init(&w.ui);tool_wifi_init(&w);desk_ui_layout_changed(&w.ui);
    desk_ui_window_focus(&w.ui,1);
    for(unsigned generation=1;generation<=2;generation++){
        assert(w.wifi.generation==generation && w.wifi_table.body.selected==-1);
        settings_click(&w,w.wifi_table.body.frame,SYSTEM_WIFI_TABLE);
        settings_click(&w,w.buttons[7].frame,SYSTEM_WIFI_CONNECT);
        struct wifi_service_command cmd;
        assert(wifi_service_take(owner,&managed,&cmd) && cmd.operation==SRV_WIFI_CONNECT);
        assert(wifi_service_finish(owner,&managed,&cmd,true));
        /* Use another window, then return to Settings to disconnect. */
        desk_ui_window_focus(&w.ui,0);tool_wifi_refresh(&w);desk_ui_window_focus(&w.ui,1);
        assert(w.buttons[8].enabled && (w.wifi.flags&SRV_WIFI_CONNECTED));
        settings_click(&w,w.buttons[8].frame,SYSTEM_WIFI_DISCONNECT);
        assert((w.wifi.flags&SRV_WIFI_DISCONNECTING) && !w.buttons[8].enabled);
        assert(wifi_service_take(owner,&managed,&cmd) && cmd.operation==SRV_WIFI_DISCONNECT);
        if(generation==1)assert(wifi_service_rearm_connection(owner,&managed,&cmd,2));
        else {
            assert(wifi_service_finish(owner,&managed,&cmd,true));
            wifi_service_seal_connection(owner,&managed,true);
        }
        tool_wifi_refresh(&w);
        assert(w.wifi.flags&(generation==1?SRV_WIFI_DISCONNECTED:SRV_WIFI_CLOSED));
    }
    wifi_service_remove(owner);
}
static void test_managed_wifi(bool realtek) {
    bool managed=true;
    static const uint8_t demers24[]="Demers2.4";
    const struct wifi_service_provider provider={&managed,realtek?"Realtek USB Wi-Fi":"Edimax",wifi_present};
    const struct mt76_peer5 peer={.complete=true,.generation=9,.observations=2,.peer={.channel=161,.ssid="Test",.ssid_size=4}};
    uint64_t owner=realtek?wifi_service_publish_fixed(&provider,9,10,demers24,sizeof demers24-1,2):
        wifi_service_publish_connection(&provider,&peer,NULL);
    assert(owner);
    tool_system_refresh(&t,1);
    assert(t.wifi_valid && t.wifi.owner==owner && t.wifi.count==1);
    assert(t.wifi.row[0].channel==(realtek?10:161) && !strcmp(t.wifi_rows[0].cells[0],realtek?"Demers2.4":"Test"));
    desk_list_select(&t.wifi_table.body,0);
    tool_system_action(&t,(struct desk_action){SYSTEM_WIFI_TABLE,DESK_WIDGET_CHANGED});
    assert(!t.buttons[5].enabled && t.buttons[7].enabled && !t.buttons[8].enabled);
    tool_system_action(&t,(struct desk_action){SYSTEM_WIFI_CONNECT,DESK_WIDGET_ACTIVATED});
    assert((t.wifi.flags&SRV_WIFI_CONNECTING) && !t.buttons[7].enabled && !t.buttons[8].enabled);
    struct wifi_service_command command;
    assert(wifi_service_take(owner,&managed,&command) && command.operation==SRV_WIFI_CONNECT);
    assert(wifi_service_finish(owner,&managed,&command,true));
    tool_system_refresh(&t,1);tool_system_layout(&t);
    assert((t.wifi.flags&SRV_WIFI_CONNECTED) && t.buttons[8].enabled);
    tool_system_action(&t,(struct desk_action){SYSTEM_WIFI_DISCONNECT,DESK_WIDGET_ACTIVATED});
    assert(t.wifi.flags&SRV_WIFI_DISCONNECTING);
    assert(wifi_service_take(owner,&managed,&command) && command.operation==SRV_WIFI_DISCONNECT);
    struct srv_wifi_select stale={SRV_WIFI_VERSION,sizeof stale,owner,t.wifi.generation,0,0};
    struct wifi_service_command old=command;old.serial++;
    assert(!wifi_service_rearm_connection(owner,&managed,&old,10));
    assert(!wifi_service_rearm_connection(owner,&managed,&command,11));
    assert(wifi_service_rearm_connection(owner,&managed,&command,10));
    assert(wifi_service_request(SRV_WIFI_CONNECT,&stale)==SRV_WIFI_STALE);
    tool_system_refresh(&t,1);
    assert((t.wifi.flags&SRV_WIFI_DISCONNECTED) && t.wifi.generation==10 && t.wifi_table.body.selected==-1);
    desk_list_select(&t.wifi_table.body,0);
    tool_system_action(&t,(struct desk_action){SYSTEM_WIFI_TABLE,DESK_WIDGET_CHANGED});
    assert(t.buttons[7].enabled && !t.buttons[8].enabled);
    tool_system_action(&t,(struct desk_action){SYSTEM_WIFI_CONNECT,DESK_WIDGET_ACTIVATED});
    assert(wifi_service_take(owner,&managed,&command) && command.operation==SRV_WIFI_CONNECT);
    assert(wifi_service_finish(owner,&managed,&command,true));
    tool_system_refresh(&t,1);
    tool_system_action(&t,(struct desk_action){SYSTEM_WIFI_DISCONNECT,DESK_WIDGET_ACTIVATED});
    assert(wifi_service_take(owner,&managed,&command) && command.operation==SRV_WIFI_DISCONNECT);
    assert(wifi_service_finish(owner,&managed,&command,true));
    wifi_service_seal_connection(owner,&managed,true);
    tool_system_refresh(&t,1);tool_system_layout(&t);
    assert((t.wifi.flags&SRV_WIFI_CLOSED) && !t.buttons[7].enabled && !t.buttons[8].enabled);
    wifi_service_remove(owner);
}
int main(void) {
    static struct tool settings={.role=DESK_APP_SETTINGS,.settings_page=SETTINGS_DEVICES};
    assert(!tool_settings_sensors(&settings) && !settings.device_sensors);
    thermal_phase=smc_phase=1;ticks+=100;
    assert(tool_settings_sensors(&settings) && settings.device_sensors);
    assert(!strcmp(settings.sensor_values[0],"65.0 °C") && !strcmp(settings.sensor_values[7],"6501.0 RPM"));
    settings.window.dirty=0;ticks+=100;
    assert(!tool_settings_sensors(&settings) && !settings.window.dirty);
    thermal_phase=smc_phase=2;ticks+=99;
    assert(!tool_settings_sensors(&settings) && !settings.window.dirty);
    ticks++;
    assert(!tool_settings_sensors(&settings) && settings.window.dirty);
    assert(!strcmp(settings.sensor_values[0],"Not available") && !strcmp(settings.sensor_values[7],"Not available"));
    thermal_phase=smc_phase=0;
    t.window.width=760;t.window.height=500;desk_ui_init(&t.ui);tool_system_init(&t);tool_system_layout(&t);desk_ui_layout_changed(&t.ui);
    assert(t.system_tabs.frame.y+t.system_tabs.frame.h<t.buttons[1].frame.y);
    assert(t.buttons[1].frame.x<t.buttons[0].frame.x && t.buttons[2].frame.x<t.buttons[12].frame.x);
    tool_system_action(&t,(struct desk_action){SYSTEM_SETTINGS,DESK_WIDGET_ACTIVATED});assert(launched==DESK_APP_SETTINGS);
    tool_system_action(&t,(struct desk_action){SYSTEM_BATTERY_START,DESK_WIDGET_ACTIVATED});assert(!control_requests);
    control_available=1;tool_system_refresh(&t,1);
    tool_system_action(&t,(struct desk_action){SYSTEM_BATTERY_START,DESK_WIDGET_ACTIVATED});assert(control_requests==1);
    tool_system_action(&t,(struct desk_action){SYSTEM_BATTERY_START,DESK_WIDGET_ACTIVATED});assert(control_requests==1);
    current_control.pending=0;control_available=0;tool_system_refresh(&t,1);
    assert(t.process_count==3 && t.processes[0].pid==2 && t.processes[2].pid==33);
    desk_list_select(&t.table.body,1);assert(t.table.navigation[1].id==9);
    desk_table_sort_indicator(&t.table,4,1);tool_system_action(&t,(struct desk_action){SYSTEM_TABLE,DESK_TABLE_SORT});
    assert(t.processes[0].pid==9 && t.table.body.selected==0);
    int before=reads;tool_system_refresh(&t,0);assert(reads==before);
    ticks+=100;phase=1;tool_system_refresh(&t,0);assert(t.process_count==2 && t.table.body.selected==0);
    tool_system_action(&t,(struct desk_action){SYSTEM_PAUSE,DESK_WIDGET_ACTIVATED});assert(t.system_paused);
    before=reads;ticks+=200;tool_system_refresh(&t,0);assert(reads==before);
    tool_system_action(&t,(struct desk_action){SYSTEM_REFRESH,DESK_WIDGET_ACTIVATED});assert(reads>before);
    phase=2;tool_system_refresh(&t,1);assert(strstr(t.status,"unavailable") && t.process_count==0 && t.table.body.selected==-1);
    phase=0;tool_system_action(&t,(struct desk_action){SYSTEM_PAUSE,DESK_WIDGET_ACTIVATED});assert(!t.system_paused && t.process_count==3);
    assert(t.network_valid && !strcmp(t.network_values[0],"10.0.2.15") && !strcmp(t.network_values[3],"52:54:00:12:34:56"));
    assert(!strcmp(t.network_values[15],"Active · net0") && !strcmp(t.network_values[16],"e1000"));
    assert(!strcmp(t.network_values[19],"Inactive · no IP configuration") && !strcmp(t.network_values[20],"usb-ecm"));
    assert(!strcmp(t.network_values[21],"02:00:00:00:00:02") && !strcmp(t.network_values[22],"Disconnected"));
    assert(!strcmp(t.network_values[5],"123") && !strcmp(t.network_values[8],"3"));
    desk_list_select(&t.table.body,1);uint64_t selected=t.table.navigation[t.table.body.selected].id;
    tool_system_action(&t,(struct desk_action){SYSTEM_NETWORK,DESK_WIDGET_ACTIVATED});
    assert(desk_tabs_selected(&t.system_tabs)==SYSTEM_NETWORK && !t.table.body.enabled && t.network_table.body.enabled);
    assert(strstr(t.status,"Updates") && !strcmp(network_state(&t),"IPv4 address configured"));
    tool_system_action(&t,(struct desk_action){SYSTEM_PAUSE,DESK_WIDGET_ACTIVATED});before=net_reads;ticks+=200;tool_system_refresh(&t,0);assert(net_reads==before);
    tool_system_action(&t,(struct desk_action){SYSTEM_REFRESH,DESK_WIDGET_ACTIVATED});assert(net_reads>before);
    net_phase=1;tool_system_refresh(&t,1);assert(!t.network_valid && strstr(network_state(&t),"unavailable") && !strcmp(t.network_values[0],"—"));
    net_phase=2;tool_system_refresh(&t,1);assert(t.network_valid && strstr(network_state(&t),"No supported") && !strcmp(t.network_values[5],"—"));
    net_phase=3;tool_system_refresh(&t,1);assert(!t.network_valid);
    tool_system_action(&t,(struct desk_action){SYSTEM_PAUSE,DESK_WIDGET_ACTIVATED});assert(!t.system_paused);
    t.window.dirty=0;ticks+=100;net_phase=4;tool_system_refresh(&t,0);assert(t.window.dirty);assert(strstr(network_state(&t),"disconnected") && !strcmp(t.network_values[12],"Disconnected") && !strcmp(t.network_values[13],"—"));
    t.window.dirty=0;ticks+=100;net_phase=5;tool_system_refresh(&t,0);assert(t.window.dirty);assert(!strcmp(t.network_values[12],"Connected") && !strcmp(t.network_values[13],"1000 Mb/s") && !strcmp(t.network_values[14],"Full duplex"));
    net_phase=0;tool_system_action(&t,(struct desk_action){SYSTEM_PROCESSES,DESK_WIDGET_ACTIVATED});assert(t.table.body.enabled && !t.network_table.body.enabled);
    assert(t.table.navigation[t.table.body.selected].id==selected);
    tool_system_action(&t,(struct desk_action){SYSTEM_DEVICES,DESK_WIDGET_ACTIVATED});
    assert(t.device_table.body.enabled && !t.table.body.enabled && !t.network_table.body.enabled);
    assert(t.devices_valid && t.device_count==2 && t.device_pci_count==1 && t.device_usb_count==1);
    assert(!strcmp(t.device_values[0][0],"HD audio controller") && !strcmp(t.device_values[0][3],"Detected"));
    assert(!strcmp(t.device_values[1][0],"Keyboard and trackpad") && !strcmp(t.device_values[1][3],"Driver active"));
    device_phase=3;tool_system_refresh(&t,1);assert(!strcmp(t.device_values[1][0],"USB Ethernet")&&!strcmp(t.device_values[1][3],"Driver active"));
    tool_system_action(&t,(struct desk_action){SYSTEM_SENSORS,DESK_WIDGET_ACTIVATED});
    assert(t.sensor_table.body.enabled && !t.device_table.body.enabled && !t.table.body.enabled);
    assert(t.thermal_valid&&!t.thermal_fresh&&!strcmp(t.sensor_values[0],"Not available"));
    assert(!strcmp(t.sensor_values[6],"Battery monitoring is stopped."));
    battery_phase=1;tool_system_refresh(&t,1);assert(!strcmp(t.sensor_values[6],"74% · Discharging"));
    battery_phase=2;tool_system_refresh(&t,1);assert(!strcmp(t.sensor_values[6],"Waiting for a fresh battery reading."));
    thermal_phase=1;tool_system_refresh(&t,1);assert(t.thermal_fresh&&!strcmp(t.sensor_values[0],"65.0 °C")&&!strcmp(t.sensor_values[1],"70.0 °C"));
    thermal_phase=2;tool_system_refresh(&t,1);assert(!t.thermal_fresh&&!strcmp(t.sensor_values[0],"Not available")&&strstr(t.sensor_values[5],"stale"));
    thermal_phase=3;tool_system_refresh(&t,1);assert(!t.thermal_valid);
    smc_phase=1;tool_system_refresh(&t,1);assert(t.smc_fresh && !strcmp(t.sensor_values[7],"6501.0 RPM"));
    smc_phase=7;tool_system_refresh(&t,1);
    assert(!strcmp(t.sensor_values[9],"145 raw") && !strcmp(t.sensor_rows[9].cells[0],"Ambient light"));
    smc_phase=4;tool_system_refresh(&t,1);assert(t.smc_fresh && !strcmp(t.sensor_values[7],"L 2162.0 / R 1991.0 RPM"));
    smc_phase=5;tool_system_refresh(&t,1);assert(t.smc_fresh && !strcmp(t.sensor_values[7],"L 0.0 / R 0.0 RPM"));
    smc_phase=6;tool_system_refresh(&t,1);assert(!t.smc_fresh && !strcmp(t.sensor_values[7],"Not available"));
    smc_phase=2;tool_system_refresh(&t,1);assert(!t.smc_fresh && !strcmp(t.sensor_values[7],"Not available") && strstr(t.sensor_values[8],"stale"));
    smc_phase=3;tool_system_refresh(&t,1);assert(!t.smc_fresh && !strcmp(t.sensor_values[7],"Not available"));
    tool_system_action(&t,(struct desk_action){SYSTEM_DEVICES,DESK_WIDGET_ACTIVATED});
    device_phase=1;tool_system_refresh(&t,1);assert(!t.devices_valid && !t.device_count);
    device_phase=2;tool_system_refresh(&t,1);assert(!t.devices_valid && !t.device_count);
    device_phase=0;tool_system_refresh(&t,1);assert(t.devices_valid && t.device_count==2);
    static uint32_t pixels[760*500];struct desk_canvas c;assert(!desk_canvas_init(&c,pixels,760,500,760));
    struct desk_rect clip={20,50,700,400};desk_clip(&c,clip);desk_ui_draw(&c,&t.ui,&desk_theme_quiet);tool_system_draw(&t,&c);
    assert(!memcmp(&clip,&c.clip,sizeof(clip)));
    for(int y=0;y<500;y++) for(int x=0;x<760;x++) if(x<20 || x>=720 || y<50 || y>=450) assert(!pixels[y*760+x]);
    tool_system_action(&t,(struct desk_action){SYSTEM_WIFI,DESK_WIDGET_ACTIVATED});
    assert(t.wifi_valid && !t.wifi.owner && !t.wifi.count && !t.buttons[5].enabled);
    struct mt76_scan_batch wb=wifi_batch();
    for(unsigned i=0;i<2;i++){
        const struct wifi_service_provider provider={&wifi_live[i],"USB Wi-Fi",wifi_present};
        const struct mt76_selection_io io={&wifi_live[i],wifi_owned};wifi_owner[i]=wifi_service_publish(&provider,&wb,&io);assert(wifi_owner[i]);
    }
    tool_system_refresh(&t,1);
    assert(t.wifi_table.body.enabled && !t.network_table.body.enabled && t.wifi.count==3 && t.wifi.adapter_count==2);
    assert(!strcmp(t.wifi_rows[0].cells[0],"A\\x00B") && !strcmp(t.wifi_rows[1].cells[0],"Hidden network"));
    for(unsigned i=1;i<3;i++){
        desk_list_select(&t.wifi_table.body,i);tool_system_action(&t,(struct desk_action){SYSTEM_WIFI_TABLE,DESK_WIDGET_CHANGED});assert(!t.buttons[5].enabled);
        tool_system_action(&t,(struct desk_action){SYSTEM_WIFI_SELECT,DESK_WIDGET_ACTIVATED});assert(!wifi_selects);
    }
    desk_list_select(&t.wifi_table.body,0);tool_system_action(&t,(struct desk_action){SYSTEM_WIFI_TABLE,DESK_WIDGET_CHANGED});assert(t.buttons[5].enabled);
    tool_system_action(&t,(struct desk_action){SYSTEM_WIFI_SELECT,DESK_WIDGET_ACTIVATED});assert(wifi_selects==1 && t.wifi.selected==0 && strstr(t.wifi_notice,"not available"));
    wifi_render_fixture(&t);
    tool_system_action(&t,(struct desk_action){SYSTEM_WIFI_ADAPTER,DESK_WIDGET_ACTIVATED});assert(t.wifi.owner==wifi_owner[1] && t.wifi_table.body.selected==-1 && !t.buttons[5].enabled);
    tool_system_action(&t,(struct desk_action){SYSTEM_WIFI_ADAPTER,DESK_WIDGET_ACTIVATED});assert(t.wifi.owner==wifi_owner[0]);
    desk_list_select(&t.wifi_table.body,0);wifi_race=true;
    tool_system_action(&t,(struct desk_action){SYSTEM_WIFI_SELECT,DESK_WIDGET_ACTIVATED});assert(t.wifi_table.body.selected==-1 && strstr(t.wifi_notice,"list changed") && t.wifi.selected==SRV_WIFI_NONE);
    for(wifi_bad=1;wifi_bad<=6;wifi_bad++){tool_system_refresh(&t,1);assert(!t.wifi_valid && !t.wifi.count && !t.buttons[5].enabled);}
    wifi_bad=0;tool_system_refresh(&t,1);wifi_live[0]=false;tool_system_refresh(&t,1);assert(t.wifi.owner==wifi_owner[1]);
    wifi_live[0]=true;tool_system_refresh(&t,1);assert(t.wifi.adapter_count==1);
    wifi_live[1]=false;tool_system_refresh(&t,1);assert(t.wifi_valid && !t.wifi.owner && !t.wifi.count);
    t.window.width=280;t.window.height=240;
    desk_tabs_select(&t.system_tabs,SYSTEM_SENSORS);tool_system_layout(&t);
    assert(desk_tabs_selected(&t.system_tabs)==SYSTEM_SENSORS);
    assert(t.sensor_table.body.frame.h>=30 && t.buttons[4].frame.x+t.buttons[4].frame.w<=280);
    assert(t.sensor_table.frame.y+t.sensor_table.frame.h<t.buttons[3].frame.y);
    assert(t.buttons[1].frame.y+t.buttons[1].frame.h<t.sensor_table.frame.y);
    assert(t.buttons[0].frame.x+t.buttons[0].frame.w<t.buttons[12].frame.x);
    t.window.width=760;t.window.height=500;desk_tabs_select(&t.system_tabs,SYSTEM_WIFI);tool_system_layout(&t);
    test_managed_wifi(false);
    test_managed_wifi(true);
    test_settings_scan(440,340);
    test_settings_scan(640,400);
    test_settings_scan(760,500);
    puts("system: PASS Wi-Fi scanning, timed repaint and fresh result without input");
    test_settings_reconnect(640,400);
    test_settings_reconnect(760,500);
    puts("system: PASS Settings pointer reconnect and both disconnects across focus and refresh");
    puts("system: PASS channel 161 Edimax and channel 10 Realtek Connect, Disconnect, fresh-generation reconnect and control retirement");
    puts("system: PASS process sorting, stable selection, refresh cadence, pause/manual refresh, errors, network ABI/state/counters, page selection preservation clipped rendering;real Wi-Fi service,adapter cycling,hidden/conflict/stale refusal,malformed ABI and disconnect invalidation");
}

long srv_smc_status(struct srv_smc_status *out) {
    *out=(struct srv_smc_status){.version=SRV_SMC_VERSION,.state=SRV_SMC_UNAVAILABLE};
    if(smc_phase)*out=(struct srv_smc_status){.version=SRV_SMC_VERSION,.state=smc_phase==3?SRV_SMC_FAULT:SRV_SMC_ACTIVE,
        .flags=SRV_SMC_FAN_VALID,.fan_millirpm=6501000,.samples=1,.sampled_us=smc_phase==2?1000000:4500000};
    if(smc_phase>=4) { out->fan_count=2;out->fan_millirpm=2162000;out->fan1_millirpm=1991000; }
    if(smc_phase==5) out->fan_millirpm=out->fan1_millirpm=0;
    if(smc_phase==6) out->flags=0;
    if(smc_phase==7) { out->flags|=SRV_SMC_AMBIENT_VALID;out->ambient_raw=145; }
    return 0;
}
