/* A single verified peer and one command pair. Only the boot supervisor
 * consumes commands. No STA calls, secrets or packet buffers in the UI. */
static struct {
    bool attempted,started,connect,connected,disconnect,closed,exited,removed;
    uint64_t owner;
    struct wifi_service_command command;
} home;

static bool home_present(void *context) {
    return context==&home && home.started;
}

static bool home_request(unsigned operation,unsigned timeout_us) {
    uint64_t deadline=timer_monotonic_us()+timeout_us;
    for(unsigned turns=0;turns<500 && timer_monotonic_us()<deadline;turns++) {
        if(wifi_service_take(home.owner,&home,&home.command))
            return home.command.operation==operation;
        if(!air_bcm4360_home_turn())break;
    }
    return false;
}

static bool home_prepare_peer(void) {
    if(!prepare_live_peer())return false;
    if(!home.attempted)return true;
    const struct wifi_service_provider ops={
        .context=&home,.label="Broadcom BCM4360",.present=home_present
    };
    home.owner=wifi_service_publish_fixed(&ops,1,AIR_HOME_CHANNEL,
        (const uint8_t *)AIR_HOME_SSID,AIR_HOME_SSID_SIZE,1);
    home.connect=home.owner && home_request(SRV_WIFI_CONNECT,1500000);
    return home.connect;
}

static void home_connected(void) {
    home.connected=home.connect && wifi_service_finish(home.owner,&home,&home.command,true);
    home.disconnect=home.connected && home_request(SRV_WIFI_DISCONNECT,4000000);
}

static void home_finish(bool clean) {
    if(home.owner) {
        home.closed=clean && home.disconnect && wifi_service_finish(home.owner,&home,&home.command,true);
        wifi_service_seal_connection(home.owner,&home,home.closed);
    }
    home.exited=air_bcm4360_home_stop();
    if(home.owner) {
        wifi_service_remove(home.owner);
        home.removed=wifi_service_snapshot(home.owner,&discovery.view)==SRV_WIFI_STALE;
    }
    console_printf("air-bcm4360: home_started=%u published=%u connect=%u connected=%u disconnect=%u closed=%u exited=%u removed=%u\n",
        (uint64_t)home.started,(uint64_t)!!home.owner,(uint64_t)home.connect,(uint64_t)home.connected,
        (uint64_t)home.disconnect,(uint64_t)home.closed,(uint64_t)home.exited,(uint64_t)home.removed);
}
