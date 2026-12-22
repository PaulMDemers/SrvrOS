/* Run the production Air client and nonblocking HTTP exchange with a
 * simulated socket, clock and file system. The host never goes online. */
#include <assert.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <srvros/sys.h>

static unsigned fault,attempts,connects,disconnects,owner,state,requests;
static long now;
static bool reconnect,internal,surprise,live,sent,received,wrote,reopened;
static unsigned char file[4096];

static int test_open(const char *name,int flags,...) {
    char path[128];
    snprintf(path,sizeof path,"/work/srvros-work/Logs/session-0123456789abcdef-00/%s-%u.bin",internal?"bcm4360":"edimax",requests);
    assert(!strcmp(path,name) && live && sent && !received);
    if(flags==O_RDONLY){assert(wrote);reopened=true;}
    else assert(flags==(O_WRONLY|O_CREAT|O_EXCL) && !wrote);
    return fault==1?-1:22;
}
static ssize_t test_write(int fd,const void *bytes,size_t n){
    assert(fd==22 && n==sizeof file && !wrote);
    memcpy(file,bytes,n);wrote=true;
    return fault==2?5:(ssize_t)n;
}
static ssize_t test_read(int fd,void *bytes,size_t n){
    assert(fd==22 && reopened);
    if(n==1)return fault==3?1:0;
    assert(n==sizeof file);
    if(fault==4)file[1023]^=1;
    memcpy(bytes,file,n);return (ssize_t)n;
}
static int test_close(int fd){assert(fd==22);return fault==5?-1:0;}
#define open test_open
#define write test_write
#define read test_read
#define close test_close
#include "../userspace/init/edimax_trial.c"
#undef open
#undef write
#undef read
#undef close

long srv_monotonic_us(void){return now;}
long srv_sleep_ticks(uint64_t ticks){assert(ticks==1);now+=10000;return 0;}
static unsigned profile_flags;
static bool saved_row;
long srv_wifi_snapshot(uint64_t id,struct srv_wifi_snapshot *s){
    if(reconnect) {
        *s=(struct srv_wifi_snapshot){.owner=4,.adapter_count=1,.generation=fault==16 && requests?2:1,
            .flags=SRV_WIFI_READY|SRV_WIFI_CONTROL|SRV_WIFI_PERSONAL|SRV_WIFI_CONNECTED|profile_flags,
            .adapter="Broadcom BCM4360",.selected=0,.count=1,.row={{.channel=fault==15?10:161,.flags=saved_row?SRV_WIFI_ROW_SAVED:0}}};
        return SRV_WIFI_OK;
    }
    if(!id && state==(surprise?SRV_WIFI_CONNECTED:SRV_WIFI_CLOSED) && owner==1 && fault!=6 && ++attempts>2){
        owner=2;state=surprise?SRV_WIFI_CONNECTED:0;
    }
    *s=(struct srv_wifi_snapshot){.owner=owner,.adapter_count=1,.generation=owner,.count=1,
        .flags=state|SRV_WIFI_CONTROL|SRV_WIFI_READY,.adapter="Edimax USB Wi-Fi",
        .row={{.name="Demers5",.flags=SRV_WIFI_ROW_SELECTABLE,.channel=161}}};
    if(fault==7 && owner==2)s->row[0].channel=1;
    return SRV_WIFI_OK;
}
long srv_wifi_connect(const struct srv_wifi_select *req){
    assert(!state && req->owner==owner && req->generation==owner && req->index==0);
    connects++;state=SRV_WIFI_CONNECTED;return SRV_WIFI_OK;
}
long srv_wifi_disconnect(const struct srv_wifi_select *req){
    assert(!live && req->index==SRV_WIFI_NONE && req->owner==owner && requests==6+owner);
    disconnects++;state=SRV_WIFI_CLOSED;return SRV_WIFI_OK;
}
long srv_net_dns(const char *host,uint32_t *ip){assert(!strcmp(host,"example.com"));*ip=fault==11?0xc0a80101:0xc0000201;return 0;}
long srv_net_connect(uint32_t ip,uint16_t port,uint64_t flags){
    assert(ip==0xc0000201 && port==80 && flags==SRV_FD_NONBLOCK && !live && state==SRV_WIFI_CONNECTED);
    live=true;sent=received=wrote=reopened=false;requests++;return 11;
}
long srv_net_error(int fd){assert(fd==11 && live);return SRV_NETERR_NONE;}
long srv_net_respond_try(int fd,const void *p,size_t n){
    assert(fd==11 && live && !sent && !memcmp(p,"GET / HTTP/1.0",14));
    sent=true;return (long)n;
}
long srv_socket_try_io(int fd,uint64_t op,void *p,size_t n,struct srv_socket_peer *peer){
    assert(!peer);
    if(fd==-1){assert(op==SRV_SOCKET_TCP_SEND_TRY);return SRV_SOCKET_TCP_TRY_ABI_VERSION;}
    assert(op==SRV_SOCKET_RECV && fd==11 && live && sent);
    if(received)return 0;
    assert(reconnect || fault || (wrote && reopened));
    received=true;
    const char *msg=fault==8?"HTTP/1.1 503 Unavailable\r\n\r\nno":
        fault==9?"HTTP/1.1 200 OK\r\n\r\n":"HTTP/1.1 200 OK\r\n\r\nok";
    assert(strlen(msg)<n);memcpy(p,msg,strlen(msg));return (long)strlen(msg);
}
long srv_close(int fd){assert(fd==11 && live);live=false;return 0;}
static unsigned echoes;
static bool standalone;
static long last_echo;
long srv_net_ping(uint32_t ip,uint16_t sequence,uint64_t timeout,uint64_t *elapsed){
    assert(internal && requests==(standalone?0:6) && !live && ip==0xc0a80101 && timeout==25 && !elapsed);
    assert(!echoes || now-last_echo>=50000);
    last_echo=now;
    ++echoes;
    assert(sequence==0x5100+echoes);
    now+=echoes==7?100000:10000;
    return fault==12 || echoes==9?-1:0;
}
long srv_net_status_info(struct srv_net_status_info *info){
    *info=(struct srv_net_status_info){.link_flags=SRV_NET_LINK_UP,.worker_started=1,.pending_count=fault==10,
        .dhcp_configured=1,.local_ip=0xc0a80102,
        .router_ip=fault==13?0xc0000202:fault==14 && echoes>=6?0xc0a80103:0xc0a80101};return 0;
}
int main(void){
    assert(air_edimax_replug_main("/work/srvros-work/Logs/session-../../x",false)==1);
    for(fault=0;fault<=10;fault++){
        owner=1;state=attempts=connects=disconnects=requests=0;now=1;
        int status=air_edimax_replug_main("/work/srvros-work/Logs/session-0123456789abcdef-00",false);
        assert(!live && status==(fault!=0));
        if(!fault)assert(connects==2 && disconnects==2 && requests==8 && now>=30000001);
        else assert(connects==1 && disconnects==(fault==6 || fault==7));
    }
    surprise=true;owner=1;requests=7;now=1;fault=state=attempts=connects=disconnects=0;
    assert(!air_edimax_replug_main("/work/srvros-work/Logs/session-0123456789abcdef-00",true));
    assert(connects==1 && disconnects==1 && requests==8 && !live);
    internal=true;
    const char *dir="/work/srvros-work/Logs/session-0123456789abcdef-00";
    assert(air_home_http_main(dir,3)==2 && air_home_http_main("../other",1)==2);
    for(fault=0;fault<=14;fault++) {
        if(fault==6 || fault==7)continue;
        state=SRV_WIFI_CONNECTED;requests=echoes=0;now=1;
        assert(air_home_http_main(dir,1)==(fault?3:0));
        if(fault==11)assert(!requests);
        if(fault==12)assert(echoes==4 && requests==6);
        if(fault==13)assert(!echoes && requests==6);
        if(fault==14)assert(echoes==6 && requests==6);
        if(!fault)assert(now>=77000000 && !air_home_http_main(dir,2) && requests==8 && echoes==1041);
        assert(!live);
    }
    reconnect=true;
    state=SRV_WIFI_CONNECTED;
    requests=0;now=1;fault=0;
    assert(!air_reconnect_main(1) && requests==1 && !live);
    assert(!air_reconnect_main(2) && requests==6 && now>=120000001 && !live);
    profile_flags=SRV_WIFI_PROFILES;
    requests=0;now=1;
    assert(air_reconnect_main(2)==2 && !requests);
    saved_row=true;
    assert(!air_reconnect_main(2) && requests==5 && now>=120000001 && !live);
    requests=0;
    profile_flags=SRV_WIFI_PROFILES|SRV_WIFI_STORAGE_ERROR;
    assert(air_reconnect_main(2)==2 && !requests);
    profile_flags=SRV_WIFI_PROFILES|SRV_WIFI_REFRESH_PENDING;
    assert(air_reconnect_main(2)==2 && !requests);
    profile_flags=0;
    saved_row=false;
    for(fault=8;fault<=16;fault++) {
        if(fault>11 && fault<15)continue;
        requests=0;now=1;
        assert(air_reconnect_main(2) && !live && requests==(fault==11 || fault==15?0:1));
    }
    reconnect=false;
    standalone=true;
    for(fault=0;fault<=14;fault=fault?fault+1:12) {
        requests=echoes=0;now=1;
        assert(air_gateway_trial_main()==(fault!=0));
        assert(!requests && !live);
        assert(echoes==(fault==12?4u:fault==13?0u:fault==14?6u:1041u));
    }
    for(fault=0;fault<=13;fault=fault?fault+1:12) {
        requests=echoes=0;now=1;
        assert(air_gateway_quick_main()==(fault!=0));
        assert(!requests && !live && echoes<=6);
    }
    puts("PASS Air HTTP pacing, in-flight file verification, replacement, stale owner, HTTP, file and TCP failure paths");
}
