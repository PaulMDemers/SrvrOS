/* Pro11,2 Unified Home, single boot CPU. The owner-only lid syscall
 * arrives between frames. Leave the USB mount and hardware mappings live.
 * Never invoke firmware sleep, change wake sources or reinitialize devices.
 * IRQs are masked except for the atomic STI/HLT wait. */
static struct {
    bool armed, failed;
    unsigned cycles, polls;
    uint64_t closed_at, last_us, last_halts, frames;
} sleep112;

static int sleep112_cycle(void) {
    if (scheduler_io_active() || !workspace_mount_hold_valid(home112_hold) ||
        !xhci_pro112_trial_input_ready() || !timer_idle_wakeup_ready()) return 0;
    struct srv_audio_status sound;
    audio_status(&sound);
    if (sound.pending) return 0;
    if (sound.state==SRV_AUDIO_PLAYING || (sound.capabilities&SRV_AUDIO_CAP_PCM_BUSY)) {
        /* Never freeze a running DMA stream on a repeating buffer. */
        audio_request(SRV_AUDIO_STOP,0);
        return 0;
    }
#ifdef SRVROS_PRO112_WIFI
    pro112_cpu_dim(false);
    if (!pro112_wifi_sleep(true)) return 0;
#endif
    if (!scheduler_s3_park()) return 0;
    uint64_t root=vmm_current_address_space();
    vmm_switch_address_space(vmm_kernel_address_space());
    bool display=live112_sleep_begin();
    bool keys=display && smc_pro112_keyboard_sleep(true);
    bool panel=keys && backlight_pro112_sleep(&broker112.token,true);
    uint64_t start=timer_monotonic_us(),halts=0;
    int lid=-1;
    if (panel) {
        do {
            uint64_t tick=timer_ticks();
            do {
                sleep112_halt();
                halts++;
            } while (timer_ticks()-tick<10);
            lid=smc_pro112_lid_parked();
        } while (lid==1);
    }
    uint64_t end=timer_monotonic_us();
    /* Restore independently, including after a failed sensor read. */
    bool lit=panel && backlight_pro112_sleep(&broker112.token,false);
    bool keyboard=keys && smc_pro112_keyboard_sleep(false);
    bool scanout=display && live112_sleep_end();
    vmm_switch_address_space(root);
    scheduler_s3_unpark();
#ifdef SRVROS_PRO112_WIFI
    pro112_wifi_sleep(false);
#endif
    bool ok=lid==0 && lit && keyboard && scanout && halts && end>start;
    sleep112.last_us=end-start;
    sleep112.last_halts=halts;
    sleep112.frames=broker112.frames;
    sleep112.armed=ok;
    sleep112.closed_at=0;
    if (ok) sleep112.cycles++;
    console_printf("pro112-s2idle: cycle=%u pid=%u frames=%u duration_us=%u halts=%u open=%u panel=%u keyboard=%u scanout=%u ok=%u\n",
        (uint64_t)sleep112.cycles,broker112.pid,broker112.frames,end-start,halts,
        (uint64_t)(lid==0),(uint64_t)lit,(uint64_t)keyboard,(uint64_t)scanout,(uint64_t)ok);
    return ok?1:-1;
}

static int sleep112_poll(void) {
    if (sleep112.failed || !unified112 || !broker112.active || broker112.vm ||
        broker112.fault || !pwm112_bound || !display_present_owned_staging(broker112.pid) ||
        broker112.pid!=process_pid(process_current())) return -1;
    int lid=smc_pro112_lid();
    if (lid==-2) return 0; /* Retry in the next gap between sensor samples. */
    sleep112.polls++;
    if (!lid) {
#ifdef SRVROS_PRO112_WIFI
        if (sleep112.closed_at) pro112_wifi_sleep(false);
#endif
        if (!sleep112.armed) console_write("pro112-s2idle: MSLD open, lid sleep ready\n");
        sleep112.armed=true;
        sleep112.closed_at=0;
        return 0;
    }
    if (lid==1) {
        if (!sleep112.armed) return 0;
        uint64_t now=timer_monotonic_us();
        /* Require two fresh closed samples after seeing the lid open. */
        if (!sleep112.closed_at || now-sleep112.closed_at>1000000) {
            sleep112.closed_at=now;
            return 0;
        }
        if (now-sleep112.closed_at<100000) return 0;
        int result=sleep112_cycle();
        if (result>=0) return result;
    }
#ifdef SRVROS_PRO112_WIFI
    pro112_wifi_sleep(false);
#endif
    sleep112.failed=true;
    console_write("pro112-s2idle: disabled after sensor or restore failure\n");
    return -1;
}

static void sleep112_report(void) {
    console_printf("pro112-s2idle-end: polls=%u cycles=%u failed=%u last_us=%u halts=%u frames_after=%u\n",
        (uint64_t)sleep112.polls,(uint64_t)sleep112.cycles,(uint64_t)sleep112.failed,
        sleep112.last_us,sleep112.last_halts,broker112.frames-sleep112.frames);
}
