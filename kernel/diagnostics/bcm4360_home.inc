/* One verified peer and a fresh generation for each command pair. Only the radio controller
 * consumes commands. No STA calls, secrets or packet buffers in the UI. */
static struct {
    bool attempted,started,connect,connected,disconnect,closed,exited,removed,exit_connected;
    uint64_t owner,scanning,scan_start,scan_us;
    unsigned turns,rejections;
    struct wifi_service_command command;
} home;

static bool home_present(void *context) {
    return context==&home && home.attempted;
}

static const struct wifi_service_provider home_provider={
    .context=&home,.label="Broadcom BCM4360",.present=home_present
};

static bool home_scan_start(void) {
    home.scanning=wifi_service_publish_scanning(&home_provider);
    if(!home.scanning || !air_bcm4360_home_start())return false;
    home.scan_start=timer_monotonic_us();
    return true;
}

/* Timings start at command acceptance, excluding the parked user wait.
 * Separate initial reattach from gaps between cooperative scan turns. */
static struct connection_clock {
    uint64_t start,resumed,attach,peak,survey_end,address_start,connected,turns;
    uint64_t setup_peak,link_peak,setup_turns,link_turns,retry_us;
    struct air_join previous;
} connection_clock;

static void home_connect_gap(uint64_t now) {
    struct connection_clock *c=&connection_clock;
    uint64_t *peak=c->survey_end?&c->link_peak:&c->setup_peak;
    uint64_t gap=now-c->resumed;
    if(gap>*peak)*peak=gap;
}

static bool home_connect_turn(void) {
    struct connection_clock *c=&connection_clock;
    if(!home.started || !home.owner || !home.connect || home.connected)return false;
    home_connect_gap(timer_monotonic_us());
    if(!air_bcm4360_home_turn())return false;
    if(c->survey_end)++c->link_turns;
    else ++c->setup_turns;
    c->resumed=timer_monotonic_us();
    return true;
}

static void home_scan_gap(uint64_t now) {
    uint64_t gap=now-connection_clock.resumed;
    if(!connection_clock.turns) {
        home_connect_gap(now);
        connection_clock.attach=now-connection_clock.start;
    }
    else if(gap>connection_clock.peak)connection_clock.peak=gap;
}

static bool home_scan_turn(void) {
    if(profiles.refreshing) {
        ++home.turns;
        return home.started && home.scanning && !home.owner && air_bcm4360_home_turn();
    }
    if(rejoin.surveyed)home_scan_gap(timer_monotonic_us());
    if(!home.started || !air_bcm4360_home_turn())return false;
    if(rejoin.surveyed) {
        ++connection_clock.turns;
        connection_clock.resumed=timer_monotonic_us();
    }
    if(epoch>1 || rejoin.surveyed)return home.owner && home.connect && !home.connected;
    if(!home.scanning || home.owner)return false;
    ++home.turns;
    return true;
}

static void home_scan_end(void) {
    if(!home.scanning)return;
    if(home.started)home.scan_us=timer_monotonic_us()-home.scan_start;
    wifi_service_remove(home.scanning);
    home.scanning=0;
}

static bool home_request(unsigned operation,unsigned timeout_us) {
    uint64_t deadline=timer_monotonic_us()+timeout_us;
    for(unsigned turns=0;turns<800 && timer_monotonic_us()<deadline;turns++) {
        if(wifi_service_take(home.owner,&home,&home.command))
            return home.command.operation==operation;
        if(!air_bcm4360_home_turn())break;
    }
    return false;
}

static bool profile_publish(uint64_t generation,uint64_t serial) {
    profile_rows();
    home.owner=wifi_service_publish_personal(&home_provider,personal.row,personal.count);
    if(!home.owner || !wifi_service_profiles(home.owner,&home,generation,serial-1,
        profiles.saved,profiles.offline,profiles.error))return false;
    if(!profiles.paused && profiles.list.count) {
#if defined(SRVROS_AIR62_SAVED) || defined(SRVROS_PRO112_WIFI)
        const bool prefer_channel=true;
#else
        const bool prefer_channel=air71_home;
#endif
        for(unsigned n=0;n<profiles.list.count;n++)
        for(unsigned pass=0;pass<(prefer_channel?2u:1u);pass++)
        for(unsigned i=0;i<personal.count;i++) {
            if((profiles.offline&(1u<<i)) || profile_find(i)!=&profiles.list.peer[n])continue;
            /* Try the saved channel before a same-name alternate. */
            if(prefer_channel && (personal.row[i].channel!=profiles.list.peer[n].channel)!=pass)continue;
            const struct srv_wifi_select select={.version=SRV_WIFI_VERSION,.size=sizeof select,
                .owner=home.owner,.generation=generation,.index=i};
            if(wifi_service_request(SRV_WIFI_CONNECT,&select)!=SRV_WIFI_OK)return false;
            profiles.automatic=true;
            profiles.autojoin++;
            profiles.retry_at=0;
            return true;
        }
    }
    if(!profiles.paused && (profiles.list.count || !personal.count)) {
        profiles.delay=profiles.delay>=30?60:profiles.delay?2*profiles.delay:10;
        if(personal.count && profiles.offline!=((1u<<personal.count)-1) && profiles.delay<30)
            profiles.delay=30;
        profiles.retry_at=timer_monotonic_us()+profiles.delay*1000000ull;
    }
    return true;
}

static bool home_publish_peer(void) {
    home_scan_end();
    if(personal.enabled) {
        rank_catalog();
        personal_catalog();
        /* Session-only Air7,1 Home accepts only an explicit, session-local join.
         * Never read saved keys or advertise Save and autojoin. */
        if(session_only) {
            if(personal.automatic || !personal.count)return false;
            home.owner=wifi_service_publish_personal(&home_provider,personal.row,personal.count);
            return home.owner!=0;
        }
        if(!personal.automatic) {
            profile_load();
            return profile_publish(1,1);
        }
        if(!personal.count)return false;
        home.owner=wifi_service_publish_personal(&home_provider,personal.row,personal.count);
        if(home.owner && personal.automatic) {
            for(unsigned i=0;i<personal.count;i++) {
                const struct wifi_observation *row=&personal.row[i];
                if(row->size==AIR_HOME_SSID_SIZE && row->channel==AIR_HOME_CHANNEL &&
                   bytes_equal(row->ssid,(const uint8_t *)AIR_HOME_SSID,row->size)) {
                    personal.index=i;
                    return wifi_service_provision(home.owner,&home,i);
                }
            }
            return false;
        }
        return home.owner!=0;
    }
    home.owner=wifi_service_publish_fixed(&home_provider,1,AIR_HOME_CHANNEL,
        (const uint8_t *)AIR_HOME_SSID,AIR_HOME_SSID_SIZE,1);
    return home.owner!=0;
}

/* Only wait for user input with PCI bus mastering disabled. Exit after
 * at least one clean Disconnect completes the automated desktop run. */
static bool personal_take(void) {
    struct srv_wifi_join j;
    if(!wifi_service_take_join(home.owner,&home,&home.command,&j))return false;
    personal.index=j.select.index;
    const struct saved_peer *saved=profile_find(personal.index);
    bool ready=personal.index<personal.count && !(profiles.offline&(1u<<personal.index)) &&
        wpa2_nonce_generate(rejoin.nonce);
    if(ready && j.length)ready=wpa2_psk_pmk(j.pass,j.length,target_name(),target_size(),rejoin.pmk);
    else if(ready && saved) {
        for(unsigned i=0;i<32;i++)rejoin.pmk[i]=saved->pmk[i];
    } else ready=false;
    profiles.retry_at=0;
    profiles.remember=ready && j.length && wifi_service_remember(home.owner,&home);
    erase_private(&profiles.candidate,sizeof profiles.candidate);
    if(profiles.remember) {
        struct saved_peer *p=&profiles.candidate;
        p->size=target_size();p->channel=target_channel();
        for(unsigned i=0;i<p->size;i++)p->ssid[i]=target_name()[i];
        for(unsigned i=0;i<32;i++)p->pmk[i]=rejoin.pmk[i];
    }
    erase_private(&j,sizeof j);
    if(!ready)home.command.operation=0;
    return true;
}

#ifdef SRVROS_PRO112_WIFI
/* Only the controller touches the provider. Publish a safe sleep point
 * inside its existing bus-master-off command wait. A quick reopen can
 * cancel at any stage, even during asynchronous disconnect. */
static bool lid_closed112,radio_wait112;
static struct srv_wifi_select resume112;
bool pro112_wifi_waiting(bool closed) {
    __atomic_store_n(&lid_closed112,closed,__ATOMIC_RELEASE);
    return __atomic_load_n(&radio_wait112,__ATOMIC_ACQUIRE);
}
static bool lid_requested112(void) {
    return __atomic_load_n(&lid_closed112,__ATOMIC_ACQUIRE);
}
static bool wait_lid112(void) {
    while (lid_requested112()) {
        __atomic_store_n(&radio_wait112,true,__ATOMIC_RELEASE);
        bool running=air_bcm4360_home_turn();
        __atomic_store_n(&radio_wait112,false,__ATOMIC_RELEASE);
        if (!running) return false;
    }
    if (resume112.owner) {
        /* Only the saved selection from our own disconnect is eligible.
         * The service checks both provider and new generation. */
        int result=wifi_service_request(SRV_WIFI_CONNECT,&resume112);
        resume112=(struct srv_wifi_select){0};
        if (result==SRV_WIFI_OK) {
            profiles.automatic=true;
            profiles.autojoin++;
            profiles.paused=false;
        }
        console_printf("pro112-s2idle-wifi: reconnect=%u\n",(uint64_t)(result==SRV_WIFI_OK));
    }
    return true;
}
#endif

static bool profile_rescan(uint64_t serial);
static bool home_wait_connect(uint64_t serial) {
    uint64_t deadline=timer_monotonic_us()+180000000;
    while((air_bcm4360_interactive() || timer_monotonic_us()<deadline) &&
          pci_read_config16(card,4)==(MEM|INTX_OFF)) {
#ifdef SRVROS_PRO112_WIFI
        if (!wait_lid112()) { rejoin.ended=rejoin.first;break; }
#endif
        if(personal.enabled && !personal.automatic?personal_take():
           wifi_service_take(home.owner,&home,&home.command)) {
            if(home.command.operation!=SRV_WIFI_CONNECT || home.command.serial!=serial)return false;
            uint64_t now=timer_monotonic_us();
            connection_clock=(struct connection_clock){.start=now,.resumed=now};
            return true;
        }
        if(personal.enabled && !personal.automatic) {
            unsigned op,index;
            bool management=wifi_service_take_management(home.owner,&home,&op,&index);
            if(management || (profiles.retry_at && timer_monotonic_us()>=profiles.retry_at)) {
                profiles.retry_at=0;
                if(management && op==SRV_WIFI_RESCAN)profiles.error=false;
                if(management && op==SRV_WIFI_FORGET) {
                    profiles.paused=true;
                    if(!profile_commit(profile_find(index),true))profiles.error=true;
                }
                if(!profile_rescan(serial))return false;
                continue;
            }
        }
        if(!air_bcm4360_home_turn()) {
            rejoin.ended=rejoin.first;
            break;
        }
    }
    return false;
}

static bool home_prepare_peer(void) {
    if(profiles.refreshing)return false;
    if(rejoin.surveyed) {
        connection_clock.survey_end=timer_monotonic_us();
        home_scan_gap(connection_clock.survey_end);
        connection_clock.resumed=connection_clock.survey_end;
    }
    if(personal.enabled && rejoin.surveying)return false;
    if(!prepare_live_peer())return false;
    if(connection_clock.retry_us && !same_join(&connection_clock.previous,&live_join))return false;
    if(!home.attempted)return true;
    if(epoch>1 || rejoin.surveyed)return home.owner && home.connect && home.command.serial==2*epoch+home.rejections-1 &&
        bytes_equal(rejoin.station,scan.station,6);
    if(!home.scanning || !home.turns)return false;
    if(rejoin.surveying)return true;
    if(!home_publish_peer())return false;
    home.connect=home_request(SRV_WIFI_CONNECT,1500000);
    return home.connect;
}

static void home_connected(void) {
    if(profiles.remember) {
        if(profile_commit(&profiles.candidate,false)) {
            profiles.saved|=1u<<personal.index;
#if defined(SRVROS_AIR71_SAVED) || defined(SRVROS_AIR62_SAVED) || defined(SRVROS_PRO112_WIFI)
            for(unsigned i=0;i<personal.count;i++)
                if(profile_equal(&profiles.candidate,personal.row[i].ssid,personal.row[i].size))
                    profiles.saved|=1u<<i;
#endif
        }
        else profiles.error=true;
        erase_private(&profiles.candidate,sizeof profiles.candidate);
        profiles.remember=false;
        wifi_service_profile_result(home.owner,&home,profiles.saved,profiles.error);
    }
#ifdef SRVROS_AIR62_SAVED
    bool automatic=profiles.automatic;
#endif
    profiles.delay=0;
    profiles.automatic=false;
    home.connected=home.connect && wifi_service_finish(home.owner,&home,&home.command,true);
#ifdef SRVROS_AIR62_SAVED
    if(home.connected && automatic)++air62_session.auto_connected;
#endif
    if(home.connected && rejoin.surveyed)connection_clock.connected=timer_monotonic_us();
}

/* Only a confirmed, successful process exit may ask the controller
 * to disconnect on Home's behalf. Use the same checked command stream
 * as Settings and honor an already queued Disconnect first. */
static bool home_exit_disconnect(void) {
    if(!air_bcm4360_home_exited())return false;
    if(!wifi_service_take(home.owner,&home,&home.command)) {
        const struct srv_wifi_select request={
            .version=SRV_WIFI_VERSION,.size=sizeof request,.owner=home.owner,
            .generation=epoch+home.rejections,.index=SRV_WIFI_NONE};
        if(wifi_service_request(SRV_WIFI_DISCONNECT,&request)!=SRV_WIFI_OK ||
           !wifi_service_take(home.owner,&home,&home.command))return false;
        home.exit_connected=true;
    }
    return home.command.operation==SRV_WIFI_DISCONNECT && home.command.serial==2*epoch+home.rejections;
}

static void home_finish(bool clean) {
    home_scan_end();
    console_printf("air-bcm4360: scan_turns=%u startup_scan_us=%u\n",(uint64_t)home.turns,home.scan_us);
    if(home.owner) {
        home.closed=clean && home.disconnect &&
            (rejoin.ended || wifi_service_finish(home.owner,&home,&home.command,true));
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
