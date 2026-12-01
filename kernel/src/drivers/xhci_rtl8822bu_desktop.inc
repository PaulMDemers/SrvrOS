/* Only this owner may run management transfers or hand the data pipes to
 * the resident network worker. The desktop submits wifi_service commands. */
static struct {
    struct bu_upload up;
    struct bu_rx rx;
    struct bu_station station;
    struct xhci_device *replacement;
    struct scheduler_wait_queue wait;
    void *context;
    bool (*begin)(void *),(*running)(void *);
    bool (*check_replug)(void);
    uint64_t owner;
    uint32_t media;
    unsigned connected,disconnected;
    bool attempted,gate,worker,registered,unsafe,started,replug,park_for_replug;
    bool check_attempted,check_passed;
} bu_desktop;

static bool bu_desktop_present(void *context) {
    const struct xhci_device *d=bu_desktop.up.device;
    return context==&bu_desktop && d && d->present && !d->removed && !d->retiring &&
        !d->slot_disabled && !d->ep0_quarantined && xhci.operational && !xhci.stopping &&
        wifi_hub_path_present(d);
}

static bool bu_desktop_driver_bound(const struct xhci_device *d) {
    return d==bu_desktop.up.device && bu_desktop.owner && !bu_desktop.unsafe && !bu_desktop.park_for_replug &&
        !d->control_failed && bu_desktop_present(&bu_desktop);
}

static bool bu_desktop_due(void *context) {return timer_ticks()>=*(const uint64_t *)context;}

static void bu_desktop_turn(void) {
    uint64_t next=timer_ticks()+1;
    if(!scheduler_wait_timeout(&bu_desktop.wait,bu_desktop_due,&next,next))scheduler_yield();
}

static bool bu_desktop_io_safe(void) {
    return !bu_desktop.gate && !xhci.sync_users && !xhci.poll_users &&
        !xhci.command_pending && !strict_control.device;
}

static bool bu_desktop_gate_try(void) {
    uint64_t flags=event_irq_save();
    bool acquired=bu_desktop_io_safe() && !scheduler_io_active() && scheduler_io_begin();
    if(acquired)bu_desktop.gate=true;
    event_irq_restore(flags);
    return acquired;
}

static bool bu_desktop_gate_wait(void) {
    for(unsigned attempt=0;attempt<200;attempt++) {
        if(bu_desktop_gate_try())return true;
        bu_desktop_turn();
    }
    return false;
}

static void bu_desktop_gate_end(void) {
    uint64_t flags=event_irq_save();
    if(bu_desktop.gate){scheduler_io_end();bu_desktop.gate=false;}
    event_irq_restore(flags);
}

static bool bu_desktop_take(struct wifi_service_command *command) {
    uint64_t flags=event_irq_save();
    bool taken=wifi_service_take(bu_desktop.owner,&bu_desktop,command);
    event_irq_restore(flags);
    return taken;
}

/* Give the AP time to process M4. Drain RX under the normal desktop gate
 * and yield between samples. Peer-shaped EAPOL is diagnostic only here. */
static bool bu_desktop_post_m4(struct bu_rx *rx) {
    enum { HOLD_US=120000, TURNS=32 };
    const struct bu_station *sta=rx->station;
    uint64_t start=timer_monotonic_us(),first_m3_us=0;
    unsigned first_completed=rx->completed,samples=0,same_m3=0,newer_m3=0,protected_rx=0,depth=0;
    bool ready=false;
    bu_desktop_gate_end();
    for(unsigned turn=0;turn<TURNS && !rx->failed && bu_desktop_present(&bu_desktop);turn++) {
        if(bu_desktop_gate_try()) {
            uint64_t flags=event_irq_save();
            bu_ip_dispatch();
            if(!rx->failed && bu_rx_owner==rx && bu_desktop_present(&bu_desktop)) {
                for(unsigned record=0;record<32;record++) {
                    const uint8_t *frame,*eapol;
                    size_t size,length;
                    if(!bu_station_next_frame(rx,&frame,&size))break;
                    protected_rx+=bu_station_ap_data(sta,frame,size);
                    if(!rtl_cu_station_eapol(&sta->peer,frame,size,&eapol,&length) || length<=99 ||
                       eapol[1]!=3 || eapol[4]!=2 || bu_ip_be16(eapol+5)!=0x13ca)continue;
                    uint64_t replay=0;
                    for(unsigned i=9;i<17;i++)replay=(replay<<8)|eapol[i];
                    if(replay<sta->handshake.replay)continue;
                    if(!same_m3 && !newer_m3)first_m3_us=timer_monotonic_us();
                    same_m3+=replay==sta->handshake.replay;
                    newer_m3+=replay>sta->handshake.replay;
                }
                bu_rx_fill(rx);
                depth=rx->posted-rx->completed;
                samples++;
                ready=depth==BU_RX_DEPTH && timer_monotonic_us()-start>=HOLD_US;
            }
            event_irq_restore(flags);
            bu_desktop_gate_end();
        }
        if(ready)break;
        bu_desktop_turn();
    }
    uint64_t end=timer_monotonic_us();
    console_printf("rtl8822bu-desktop-post-m4: generation=%u start_us=%u end_us=%u elapsed_us=%u samples=%u completions=%u depth=%u m4_radio_ack=%u same_m3=%u newer_m3=%u first_m3_us=%u protected_rx=%u ready=%u\n",
        sta->generation,start,end,end-start,(uint64_t)samples,(uint64_t)(rx->completed-first_completed),
        (uint64_t)depth,(uint64_t)bu_ccx_acked(&sta->m4_tx.radio),(uint64_t)same_m3,(uint64_t)newer_m3,
        first_m3_us,(uint64_t)protected_rx,(uint64_t)ready);
    return ready;
}

static bool bu_desktop_request_settled(void *context,uint64_t epoch) {
    if(!bu_ip_current(context,epoch))return false;
    const struct xhci_device *d=bu_ip.rx->device;
    return bu_ip.accepting && !bu_ip.queued &&
        bu_ip.request_ordinal && !bu_ip.request_retry_ordinal &&
        bu_ip.completed==bu_ip.posted && bu_ip.completed==bu_ip.request_ordinal &&
        bu_ip.rx->station->request_tx.usb && !d->bulk_pending &&
        !d->control_pending && !d->control_failed && !d->ep0_quarantined;
}

static bool bu_desktop_network_start(struct bu_upload *up,struct bu_rx *rx) {
    bu_ip_prepare(up,rx,true);
    if(!bu_desktop.registered) {
        bool registered=net_bounded_connection_adapter_switching()?net_device_register_bounded_wifi(&bu_ip.ops):
            net_device_registry_empty() && net_device_register(&bu_ip.ops);
        if(!registered)return false;
        bu_desktop.registered=true;
    }
    bu_ip.live=bu_ip.accepting=true;
    bu_ip.deadline=timer_monotonic_us()+BU_IP_TIMEOUT_US;
    bu_ip.opened=net_bounded_probe_init_connection(&bu_ip.probe,&bu_ip.io,&bu_ip.ops,
        bu_ip.generation,bu_ip.deadline);
    bu_ip.dhcp=bu_ip.opened && net_dhcp_request_connection(&bu_ip.probe,bu_desktop_request_settled)>0;
    if(bu_ip.dhcp_mac[BU_MAC_REQUEST].attempted)bu_ip_sample_mac(rx,BU_MAC_VERDICT);
    const struct net_dhcp_observation *dhcp=&bu_ip.probe.dhcp_observation;
    console_printf("rtl8822bu-desktop-dhcp: generation=%u opened=%u xid=%x ordinal=%u discover=%u offer=%u request=%u ack=%u rejected=%u end=%u polls=%u elapsed_us=%u request_retries=%u\n",
        bu_ip.generation,(uint64_t)bu_ip.opened,(uint64_t)bu_ip.discover_xid,(uint64_t)bu_ip.discover_ordinal,
        dhcp->discover_queued,dhcp->accepted_offer,dhcp->request_queued,dhcp->accepted_ack,
        dhcp->rejected,dhcp->end_reason,dhcp->polls,dhcp->elapsed_us,dhcp->request_retries);
    bu_desktop.worker=bu_ip.dhcp && bu_ip_drain() && !bu_ip.failed &&
        net_bounded_connection_start_worker(&bu_ip.probe,bu_desktop_io_safe);
    console_printf("rtl8822bu-desktop-data: generation=%u dhcp=%u worker=%u\n",
        bu_ip.generation,(uint64_t)bu_ip.dhcp,(uint64_t)bu_desktop.worker);
    return bu_desktop.worker;
}

/* Leave the gate held for management frames and endpoint retirement. Let
 * the worker run between retries so existing TCP close can complete. */
static bool bu_desktop_stop_worker(void) {
    for(unsigned attempt=0;attempt<400;attempt++) {
        if(!bu_desktop.gate && !bu_desktop_gate_wait())break;
        if(!bu_desktop.worker || net_bounded_connection_stop_worker(&bu_ip.probe)) {
            bu_desktop.worker=false;
            return true;
        }
        bu_desktop_gate_end();
        bu_desktop_turn();
    }
    return false;
}

static bool bu_desktop_retire_provider(void) {
    if(!bu_desktop.registered)return true;
    bu_ip.retired=net_device_retire(&bu_ip.ops);
    if(bu_ip.retired)bu_desktop.registered=false;
    return bu_ip.retired;
}

static bool bu_desktop_pause(struct bu_rx *rx) {
    struct xhci_device *d=rx->device;
    uint32_t grant,media,pause;
    const uint32_t passive=(rx->rf_grant_saved&~BU_RX_RF_GRANT_MASK)|BU_RX_RF_GRANT_LOW;
    return bu_write(d,BU_TXPAUSE,1,0xff) && bu_read(d,BU_TXPAUSE,1,&pause) && pause==0xff &&
        bu_update(d,BU_CR+2,1,3,bu_desktop.media) && bu_read(d,BU_CR+2,1,&media) &&
        (media&3)==bu_desktop.media && bu_rx_rf_grant_read(d,&grant) &&
        bu_rx_rf_grant_write(d,(grant&~BU_STA_GRANTS)|(passive&BU_STA_GRANTS)) &&
        bu_rx_scan_guard(d) && bu_station_prime_rx(rx);
}

/* Leave an associated failure visible to the AP sampler. This is after the
 * DHCP verdict and sends no extra frames. Release the gate during the wait. */
static void bu_desktop_observe_failed_dhcp(struct bu_rx *rx) {
    if(!bu_ip.opened || bu_ip.dhcp || !rx->station->discover_tx.usb ||
       bu_ip.queued || rx->device->bulk_pending || rx->failed)return;
    uint64_t start=timer_monotonic_us();
    unsigned sampled=0;
    for(unsigned tick=0;tick<64 && timer_monotonic_us()-start<550000 &&
        !rx->failed && bu_desktop_present(&bu_desktop);tick++) {
        if(bu_desktop_gate_try()) {
            uint64_t flags=event_irq_save();
            bu_ip_dispatch();
            if(bu_ip_current(&bu_ip,rx->station->generation)) {
                bu_ip_receive(rx,32,false);
                sampled++;
            }
            event_irq_restore(flags);
            bu_desktop_gate_end();
        }
        bu_desktop_turn();
    }
    bu_ip.late_window=sampled!=0;
    console_printf("rtl8822bu-desktop-ap-window: generation=%u elapsed_us=%u rx_samples=%u\n",
        rx->station->generation,timer_monotonic_us()-start,(uint64_t)sampled);
}

static void bu_desktop_log_dhcp_rx(void) {
    static const char *const windows[]={"offer","ack","late"};
    for(unsigned i=0;i<BU_DHCP_WINDOWS;i++) {
        const struct bu_dhcp_rx_trace *t=&bu_ip.dhcp_rx[i];
        console_printf("rtl8822bu-desktop-dhcp-rx: generation=%u window=%s completions=%u records=%u bad_length=%u c2h=%u crc=%u icv=%u group=%u directed=%u group_crc=%u group_icv=%u group_hw_decrypted=%u group_ccmp_reject=%u group_llc_reject=%u group_ethernet=%u directed_ccmp_reject=%u directed_llc_reject=%u directed_ethernet=%u\n",
            bu_ip.generation,windows[i],(uint64_t)t->completions,(uint64_t)t->records,
            (uint64_t)t->bad_length,(uint64_t)t->c2h,(uint64_t)t->crc,(uint64_t)t->icv,
            (uint64_t)t->group,(uint64_t)t->directed,(uint64_t)t->group_crc,(uint64_t)t->group_icv,
            (uint64_t)t->group_hw_decrypted,(uint64_t)t->group_ccmp_reject,(uint64_t)t->group_llc_reject,
            (uint64_t)t->group_ethernet,(uint64_t)t->directed_ccmp_reject,
            (uint64_t)t->directed_llc_reject,(uint64_t)t->directed_ethernet);
        console_printf("rtl8822bu-desktop-dtim: generation=%u window=%s beacons=%u dtim=%u group_pending=%u first_us=%u last_us=%u\n",
            bu_ip.generation,windows[i],(uint64_t)t->beacons,(uint64_t)t->dtim,(uint64_t)t->dtim_group,
            t->first_dtim_us,t->last_dtim_us);
    }
}

static void bu_desktop_log_dhcp_mac(void) {
    static const char *const phases[]={"request","verdict","late"};
    for(unsigned i=0;i<BU_MAC_PHASES;i++) {
        const struct bu_dhcp_mac_sample *s=&bu_ip.dhcp_mac[i];
        if(!s->attempted)continue;
        console_printf("rtl8822bu-desktop-dhcp-mac: generation=%u sample=%s start_us=%u end_us=%u sampled=%u selector=%x restored=%u cck_ok=%u ofdm_ok=%u ht_ok=%u full_drop=%u dma_valid=%x queue=%x status=%x pointer=%x state=%u dequeue=%x posted_before=%u completed_before=%u posted=%u completed=%u consumed=%u\n",
            bu_ip.generation,phases[i],s->start_us,s->end_us,(uint64_t)s->report.sampled,
            (uint64_t)s->report.selector,(uint64_t)s->report.restored,(uint64_t)s->counters[0],
            (uint64_t)s->counters[1],(uint64_t)s->counters[2],(uint64_t)s->counters[3],
            (uint64_t)s->dma_valid,(uint64_t)s->queue,(uint64_t)s->status,(uint64_t)s->pointer,
            (uint64_t)s->state,s->dequeue,(uint64_t)s->posted_before,(uint64_t)s->completed_before,
            (uint64_t)s->posted,(uint64_t)s->completed,(uint64_t)s->consumed);
    }
}

enum bu_desktop_result { BU_DESKTOP_TERMINAL, BU_DESKTOP_CYCLE, BU_DESKTOP_RETRY };

static void bu_desktop_check_replacement(uint64_t generation,struct wifi_service_command *disconnect) {
    bu_desktop.check_attempted=true;
    /* The resident worker must be free to serve the userspace socket. */
    bu_desktop.check_passed=bu_desktop.check_replug();
    struct srv_wifi_select request={.version=SRV_WIFI_VERSION,.size=sizeof request,
        .owner=bu_desktop.owner,.generation=generation,.index=SRV_WIFI_NONE};
    uint64_t flags=event_irq_save();
    long result=wifi_service_request(SRV_WIFI_DISCONNECT,&request);
    event_irq_restore(flags);
    /* Honor a user Disconnect already queued while the checks were running. */
    bool taken=bu_desktop_take(disconnect);
    console_printf("rtl8822bu-replug-check: generation=%u passed=%u disconnect_request=%u taken=%u\n",
        generation,(uint64_t)bu_desktop.check_passed,(uint64_t)result,(uint64_t)taken);
}

static enum bu_desktop_result bu_desktop_connection(struct bu_upload *up,struct bu_rx *rx,
    const struct wifi_service_command *connect,struct wifi_service_command *disconnect) {
    struct bu_station *sta=rx->station;
    uint64_t flags=event_irq_save();
    bool joined=bu_station_join(up,rx);
    event_irq_restore(flags);
    bool settled=joined && bu_desktop_post_m4(rx);
    if(joined && !bu_desktop_gate_wait()){bu_desktop.unsafe=true;return BU_DESKTOP_TERMINAL;}
    flags=event_irq_save();
    bool live=settled && bu_desktop_present(&bu_desktop) && !rx->failed && bu_desktop_network_start(up,rx);
    bool reported=wifi_service_finish(bu_desktop.owner,&bu_desktop,connect,live);
    bool published=reported && live;
    if(published)bu_desktop.connected++;
    if(!live)bu_ip.accepting=false;
    event_irq_restore(flags);
    bu_desktop_gate_end();
    if(joined && !live)bu_desktop_observe_failed_dhcp(rx);
    if(published && bu_desktop.replacement && bu_desktop.check_replug && !bu_desktop.check_attempted)
        bu_desktop_check_replacement(sta->generation,disconnect);
    while(published && !disconnect->serial && bu_desktop_present(&bu_desktop) && bu_ip_current(&bu_ip,sta->generation) &&
          bu_desktop.running(bu_desktop.context) && !bu_desktop_take(disconnect))bu_desktop_turn();

    if(!bu_desktop_stop_worker()){bu_desktop.unsafe=true;return BU_DESKTOP_TERMINAL;}
    flags=event_irq_save();
    bool drained=true,net_clean=!settled;
    if(bu_ip.live) {
        if(bu_ip.late_window && bu_ip.dhcp_mac[BU_MAC_REQUEST].attempted)bu_ip_sample_mac(rx,BU_MAC_LATE);
        bu_ip.accepting=false;
        bu_ip.deadline=timer_monotonic_us()+BU_IP_OUT_US;
        drained=bu_ip_drain();
        struct net_bounded_probe *probe=&bu_ip.probe;
        if(drained && bu_ip.opened && !bu_ip.failed)
            net_clean=probe->disconnected || (probe->failed?net_bounded_connection_abort_bootstrap(probe):
                net_bounded_probe_disconnect(probe));
        if(!net_clean && probe->identity && !probe->closed)(void)net_bounded_probe_finish(probe);
        const struct net_dhcp_observation *dhcp=&bu_ip.probe.dhcp_observation;
        if(bu_ip.opened) {
            bu_desktop_log_dhcp_rx();
            bu_desktop_log_dhcp_mac();
            bu_ip_log_l3();
        }
        console_printf("rtl8822bu-desktop-dhcp-ack: generation=%u request_xid=%x request_ordinal=%u waiting=%u late=%u wrong_xid=%u first_us=%u stack_acks=%u stack_naks=%u accepted=%u rejected=%u first_reject=%u last_reject=%u retry_xid=%x retry_ordinal=%u\n",
            sta->generation,(uint64_t)bu_ip.request_xid,(uint64_t)bu_ip.request_ordinal,
            (uint64_t)bu_ip.ack_waiting,(uint64_t)bu_ip.ack_late,(uint64_t)bu_ip.ack_wrong_xid,bu_ip.first_ack_us,
            dhcp->acks,dhcp->naks,dhcp->accepted_ack,dhcp->rejected,dhcp->first_reject,dhcp->last_reject,
            (uint64_t)bu_ip.request_retry_xid,(uint64_t)bu_ip.request_retry_ordinal);
        bu_ip.live=false;
        rtl_cu_erase(bu_ip.queue,sizeof bu_ip.queue);
        rtl_cu_erase(bu_ip.plain,sizeof bu_ip.plain);
        rtl_cu_erase(bu_ip.ethernet,sizeof bu_ip.ethernet);
    }
    bool closed=bu_station_close(up,rx,bu_desktop_present(&bu_desktop) &&
        drained && !up->device->bulk_pending);
    bool paused=closed && bu_desktop_pause(rx);
    bool reusable=reported && net_clean && paused && !rx->failed &&
        !up->device->bulk_pending && !up->device->control_pending && !up->device->control_failed &&
        bu_desktop_present(&bu_desktop);
    console_printf("rtl8822bu-desktop-link: generation=%u joined=%u disconnected=%u drained=%u paused=%u erased=%u\n",
        sta->generation,(uint64_t)joined,(uint64_t)(paused && disconnect->serial),
        (uint64_t)drained,(uint64_t)paused,(uint64_t)sta->keys_erased);
    event_irq_restore(flags);
    if(!reusable)return BU_DESKTOP_TERMINAL;
    if(published && disconnect->serial)return BU_DESKTOP_CYCLE;
    return !live?BU_DESKTOP_RETRY:BU_DESKTOP_TERMINAL;
}

static const char *bu_desktop_window(struct bu_upload *up,struct bu_rx *rx) {
    struct bu_station *sta=rx->station;
    static const uint8_t ssid[]=RTL_CU_STATION_SSID;
    uint32_t media;
    if(!bu_read(rx->device,BU_CR+2,1,&media))return "desktop-media";
    bu_desktop.media=media&3;
    const struct wifi_service_provider provider={&bu_desktop,"Netgear USB Wi-Fi",bu_desktop_present};
    uint64_t flags=event_irq_save();
    bu_desktop.owner=wifi_service_publish_fixed(&provider,sta->generation,RTL_CU_STATION_CHANNEL,ssid,
        sizeof ssid-1,rx->target);
    event_irq_restore(flags);
    if(!bu_desktop.owner)return "desktop-provider";
    bu_desktop_gate_end();
    if(!bu_desktop.started)bu_desktop.started=bu_desktop.begin(bu_desktop.context);
    bool passed=bu_desktop.started,sealed=false;
    while(bu_desktop.started && !bu_desktop.unsafe && bu_desktop_present(&bu_desktop) &&
          bu_desktop.running(bu_desktop.context)) {
        struct wifi_service_command connect={0},disconnect={0};
        if(sealed || !bu_desktop_take(&connect)){bu_desktop_turn();continue;}
        if(!bu_desktop_gate_wait()){passed=false;break;}
        enum bu_desktop_result closed=connect.operation==SRV_WIFI_CONNECT?
            bu_desktop_connection(up,rx,&connect,&disconnect):BU_DESKTOP_TERMINAL;
        passed=passed && closed!=BU_DESKTOP_TERMINAL;
        flags=event_irq_save();
        if(closed==BU_DESKTOP_CYCLE)bu_desktop.disconnected++;
        if(passed && closed==BU_DESKTOP_CYCLE && bu_desktop.replug && !bu_desktop.replacement) {
            /* Keep Disconnecting visible until endpoint retirement is proven. */
            bu_desktop.park_for_replug=true;
            event_irq_restore(flags);
            break;
        }
        uint64_t generation=sta->generation+1;
        bool rearm=!bu_desktop.check_attempted && (closed==BU_DESKTOP_CYCLE?
            wifi_service_rearm_connection(bu_desktop.owner,&bu_desktop,&disconnect,generation):
            closed==BU_DESKTOP_RETRY && wifi_service_retry_connection(bu_desktop.owner,&bu_desktop,&connect,generation));
        if(!disconnect.serial)
            console_printf("rtl8822bu-desktop-retry: generation=%u ready=%u next=%u\n",
                sta->generation,(uint64_t)rearm,rearm?generation:0);
        if(rearm) {
            /* Preserve the discovered peer and the hardware's sequence frontier. */
            const struct rtl_cu_station_peer peer=sta->peer;
            const uint8_t *pmk=sta->pmk;
            unsigned sequence=sta->sequence;
            uint64_t control=sta->control_return_us;
            rtl_cu_erase(sta,sizeof *sta);
            *sta=(struct bu_station){.peer=peer,.pmk=pmk,.sequence=sequence,.control_return_us=control,
                .cut=BU_STATION_IP,.generation=generation,.desktop=true};
        } else {
            wifi_service_seal_connection(bu_desktop.owner,&bu_desktop,closed==BU_DESKTOP_CYCLE);
            sealed=true;
        }
        event_irq_restore(flags);
        if(!bu_desktop.unsafe)bu_desktop_gate_end();
    }
    if(!bu_desktop.gate && !bu_desktop_gate_wait())bu_desktop.unsafe=true;
    flags=event_irq_save();
    if(!bu_desktop.park_for_replug)wifi_service_remove(bu_desktop.owner);
    if(!bu_desktop.unsafe && !bu_desktop.park_for_replug && !bu_desktop_retire_provider())
        bu_desktop.unsafe=true;
    event_irq_restore(flags);
    unsigned required=net_bounded_connection_adapter_switching()?1:2;
    return passed && !bu_desktop.unsafe &&
        (bu_desktop.park_for_replug || (bu_desktop.connected>=required && bu_desktop.disconnected>=required))?
        NULL:"desktop-incomplete";
}

/* Only the already parked Netgear leaf may be replaced. Keep the old record
 * and DMA allocated even when Enable Slot returns the same numerical ID. */
static const char *bu_replug_step(struct xhci_device *old,uint64_t *stable_at) {
    struct xhci_device *hub=device_by_slot(old->parent_slot_id);
    if(!hub || device_removed(hub) || hub->control_failed || hub->ep0_quarantined ||
       xhci.command_failed || !xhci.operational || xhci.stopping)return "hub-unavailable";
    if(hub->tt_cleanup_owner)return NULL;
    if(!wifi_hub_status_idle(hub))return hub->hub_status_pending && !hub->control_failed?NULL:"hub-busy";
    uint8_t port=old->hub_port_id;
    uint32_t status;
    if(!hub_get_port_status(hub,port,&status))return "hub-status";
    apply_hub_port_status(hub,port,status);

    if(!old->slot_disabled) {
        if(status&USB_HUB_PORT_CONNECTION)return NULL;
        if(!old->removed || !xhci_retire_slot(old->slot_id) ||
           !old->slot_disabled || xhci.dcbaa[old->slot_id])return "disable-slot";
        old->wifi_replaced=true;
        console_printf("rtl8822bu-replug: phase=removed port=%u slot=%u disabled=1\n",
            (uint64_t)port,(uint64_t)old->slot_id);
        return NULL;
    }

    const uint32_t connected=USB_HUB_PORT_CONNECTION|USB_HUB_PORT_POWER;
    if((status&connected)!=connected || (status&(0x1cu|USB_HUB_PORT_LOW_SPEED))) {
        *stable_at=0;
        return NULL;
    }
    uint64_t now=timer_monotonic_us();
    if(!*stable_at) {*stable_at=now;return NULL;}
    if(now<*stable_at)return "clock";
    if(now-*stable_at<100000)return NULL;
    if(now>UINT64_MAX-500000 ||
       !reset_connected_hub_port(hub,port,status,&status,now+500000) || hub_status_speed(status)!=old->speed)
        return "hub-reset";
    if(!wait_microframes(80) || !hub_get_port_status(hub,port,&status) ||
       (status&(0xffff0000u|0x1cu|USB_HUB_PORT_LOW_SPEED)) ||
       (status&(connected|USB_HUB_PORT_ENABLE|USB_HUB_PORT_HIGH_SPEED))!=
           (connected|USB_HUB_PORT_ENABLE|USB_HUB_PORT_HIGH_SPEED))return "hub-after-reset";

    struct xhci_trb event;
    unsigned drained=0;
    while(drained<XHCI_EVENT_TRB_COUNT && poll_event(&event)) {
        dispatch_transfer_event(&event);
        drained++;
    }
    if(drained==XHCI_EVENT_TRB_COUNT)return "event-drain";

    struct xhci_device *next=allocate_device_record();
    if(!next)return "record";
    *next=(struct xhci_device){.present=true,.port_id=old->port_id,.parent_slot_id=old->parent_slot_id,
        .hub_port_id=port,.speed=old->speed,.route_string=old->route_string,.slot_type=old->slot_type,
        .hub_port_status=status,.ep0_max_packet=default_ep0_packet_for_speed(old->speed)};
    bu_desktop.replacement=next;
    uint16_t length;
    if(!read_device_descriptors(next,&length) || length!=53)return "descriptors";
    const char *failure=rtl8822bu_identify(next,hub);
    if(failure)return failure;
    xhci.routed_devices++;
    next->stage="netgear-hub-reattached";
    console_printf("rtl8822bu-replug: phase=identified port=%u old_slot=%u slot=%u fresh=1\n",
        (uint64_t)port,(uint64_t)old->slot_id,(uint64_t)next->slot_id);
    return NULL;
}

static bool bu_wait_replacement(struct xhci_device *old,bool *return_safe) {
    const char *failure=NULL;
    uint64_t stable_at=0;
    /* The sealed network registry keeps the logical adapter. Park its facade
     * with no live scope, worker, or reference to the old USB lifetime. */
    if(!xhci.dcbaa || !old || !old->slot_id || old->slot_disabled ||
       bu_rx_owner || bu_desktop.worker || !bu_desktop.registered || bu_ip.live || bu_ip.accepting ||
       !bu_ip.probe.disconnected || !net_device_selected_is(&bu_ip.ops) ||
       old->bulk_pending || old->control_pending || old->ep0_quarantined) {
        *return_safe=false;
        return false;
    }
    uint64_t flags=event_irq_save();
    bu_ip.up=NULL;
    bu_ip.rx=NULL;
    wifi_service_seal_connection(bu_desktop.owner,&bu_desktop,true);
    event_irq_restore(flags);
    bu_desktop_gate_end();
    console_write("rtl8822bu-replug: phase=parked port=4 worker_retired=1 endpoints_stopped=1\n");
    while(bu_desktop.running(bu_desktop.context)) {
        if(bu_desktop_gate_try()) {
            uint64_t flags=event_irq_save();
            failure=bu_replug_step(old,&stable_at);
            event_irq_restore(flags);
            if(failure || bu_desktop.replacement)break;
            bu_desktop_gate_end();
        }
        bu_desktop_turn();
    }
    flags=event_irq_save();
    wifi_service_remove(bu_desktop.owner);
    bu_desktop.owner=0;
    if(failure) {
        struct xhci_device *next=bu_desktop.replacement;
        if(xhci.command_pending || xhci.command_failed ||
           (next && next->slot_id && !xhci_retire_slot(next->slot_id))) *return_safe=false;
        console_printf("rtl8822bu-replug: phase=failed reason=%s safe=%u\n",
            failure,(uint64_t)*return_safe);
    }
    event_irq_restore(flags);
    return !failure && bu_desktop.replacement;
}
