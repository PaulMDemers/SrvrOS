#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <srvros/sys.h>
#include <srvros/syscall_numbers.h>
#define desk_log(...) ((void)0)
#include "../userspace/deskd/wifi_reconnect.h"

static unsigned started,failed;
static bool busy,running;
long srv_exec(const struct srv_exec_request *req) {
    assert(!running && !strcmp(req->path,"/init") && req->flags==SRV_EXEC_BACKGROUND);
    assert(!strcmp(req->argv[1],"--air-reconnect") && !req->argv[3]);
    assert(!strcmp(req->argv[2],started?"2":"1"));
    assert(++started<=2);
    running=true;
    return 100+started;
}
long srv_wait(uint64_t pid,uint64_t *status,uint64_t flags) {
    assert(running && pid==100+started && flags==SRV_WAIT_NOHANG);
    if(busy)return 0;
    *status=failed;
    running=false;
    return pid;
}
long srv_net_status_info(struct srv_net_status_info *info) {
    *info=(struct srv_net_status_info){.worker_started=busy};
    return 0;
}

int main(void) {
    for(failed=0;failed<=1;failed++) {
        struct wifi_reconnect r={0};
        struct srv_wifi_snapshot v={.adapter="Broadcom BCM4360",.adapter_count=1,.owner=7,
            .generation=1,.flags=SRV_WIFI_CONNECTED|SRV_WIFI_PERSONAL,.count=1,.row={{.channel=10}}};
#define STEP(want) assert(!strcmp(reconnect_update(&r,&v,"idle",false),want))
        started=0;
        STEP("idle");
        r.phase=REJOIN_FIRST;
        STEP("Testing");
        busy=true;
        STEP("Testing");
        busy=false;
        STEP(failed?"First failed":"Disconnect");
        v.flags=SRV_WIFI_DISCONNECTED|SRV_WIFI_PERSONAL;
        v.selected=SRV_WIFI_NONE;
        STEP("idle");
        v.generation++;
        busy=true;
        STEP("idle");
        busy=false;
        STEP("Join 161");
        v.selected=0;
        v.flags=SRV_WIFI_CONNECTED|SRV_WIFI_PERSONAL;
        STEP("Need 161");
        v.row[0].channel=161;
        STEP("Test 161");
        STEP(failed?"Net failed":"Net OK");
        STEP(failed?"Net failed":"Net OK");
        assert(!r.pid && !running && started==2);
        /* The combined Home trial begins with a fresh channel-161 join. */
        r=(struct wifi_reconnect){.phase=REJOIN_SECOND};
        started=1;
        v.generation=1;
        v.row[0].channel=10;
        STEP("Need 161");
        v.row[0].channel=161;
        STEP("Test 161");
        STEP(failed?"Net failed":"Net OK");
        STEP(failed?"Net failed":"Net OK");
        assert(!running && started==2);
        r=(struct wifi_reconnect){.phase=REJOIN_SECOND,.saved_only=true};
        started=1;
        STEP("idle");
        v.flags|=SRV_WIFI_PROFILES;
        STEP("idle");
        v.row[0].flags|=SRV_WIFI_ROW_SAVED;
        STEP("Test 161");
        STEP(failed?"Net failed":"Net OK");
        assert(!running && started==2);
    }
    puts("PASS Home manual disconnect, clean idle, channel gate and HTTP child outcomes");
}
