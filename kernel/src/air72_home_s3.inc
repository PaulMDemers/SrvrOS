/* One attended sleep at the first desktop, before handing STA its
 * rings. The radio worker waits in BCM_OPEN_HOME throughout. Home has
 * its real PID and native presentation lease but no input worker yet. */
extern bool intel_air72_s3_cycle(bool (*sleep)(void));
extern void intel_air72_s3_report(void);
extern uint64_t intel_air72_s3_frames(void);
static uint64_t home_wake_frames;
static uint64_t home_park_ticket;

static _Noreturn void air72_end_trial(void) {
    __asm__ volatile("sti" ::: "memory");
    if (workspace_active()) {
        (void)workspace_log_stop();
        if (!workspace_unmount()) halt_forever();
    }
    if (s3_air72_resume_ticket()) s3_air72_finish_session();
    arch_reboot_unattended();
    halt_forever();
}

/* Invoked with interrupts off and the panel powered down. Only the
 * pre-existing remount task and kernel workers may run before thaw. */
static bool air72_home_dark(void) {
    if (!s3_air72_hold_display(bcm_home_pid) || !workspace_sleep_parked(home_park_ticket)) return false;
    s3_air72_progress(1);
    bool usb=xhci_sleep_rehearse(block_parent(workspace_parked_device()),
        air72_arm_with_usb_halted,XHCI_SLEEP_RESET);
    uint64_t ticket=s3_air72_resume_ticket();
    __asm__ volatile("sti" ::: "memory");
    if (!usb || !ticket) {
        if (!ticket && usb && workspace_sleep_parked(home_park_ticket))
            (void)workspace_sleep_reopen(home_park_ticket);
        air72_end_trial();
    }
    xhci_set_trackpad_pointer(true);
    xhci_set_trackpad_gestures(true);
    bool input=xhci_resume_input();
    console_printf("air72-input: keyboard_trackpad=%u\n",(uint64_t)input);
    if (!finish_workspace_resume(home_park_ticket,ticket)) halt_forever();
    console_write("air72-s3: kernel_resumed=1 scheduler=1 workspace=1\n");
    __asm__ volatile("cli" ::: "memory");
    bool wlan=input && s3_air72_home_devices() && air_bcm4360_resume_card();
    console_printf("air72-wlan: silicon=%u master=0\n",(uint64_t)wlan);
    return wlan;
}

static void air72_home_suspend(void) {
    uint64_t start=timer_monotonic_us();
    uint64_t pid=bcm_home_pid;
    bool held=false;
    while (home_attached && bcm_home_ready && bcm_state()==BCM_OPEN_HOME &&
           bcm_job.caller==scheduler_current_thread_id() && bcm_job.owner &&
           timer_monotonic_us()-start<10000000 && bcm_desktop_turn()) {
        if (timer_monotonic_us()-start<2500000 || !gui_server_is_owner(pid) ||
            !workspace_suspend_ready() || !scheduler_home_hold()) continue;
        held=true;
        break;
    }
    console_printf("air72-home-park: pid=%u frozen=%u\n",pid,(uint64_t)held);
    if (!held || !prepare_workspace_resume() || !workspace_log_s3_prepare(false))
        air72_end_trial();
    bool owner=s3_air72_hold_display(pid);
    if (owner) home_park_ticket=workspace_sleep_park();
    bool parked=owner && workspace_sleep_parked(home_park_ticket);
    bool blank=parked && display_present_blank(pid,true);
    bool retained=blank && s3_air72_hold_display(pid);
    console_printf("air72-display-park: pid=%u owner=%u disk=%u blank=%u retained=%u\n",
        pid,(uint64_t)owner,(uint64_t)parked,(uint64_t)blank,(uint64_t)retained);
    if (!retained) {
        if (workspace_sleep_parked(home_park_ticket)) (void)workspace_sleep_reopen(home_park_ticket);
        air72_end_trial();
    }
    __asm__ volatile("cli" ::: "memory");
    bool restored=intel_air72_s3_cycle(air72_home_dark);
    __asm__ volatile("sti" ::: "memory");
    intel_air72_s3_report();
    if (!s3_air72_resume_ticket() && workspace_sleep_parked(home_park_ticket))
        (void)workspace_sleep_reopen(home_park_ticket);
    bool live=restored && s3_air72_hold_display(pid) && !process_exit_status(pid,NULL) &&
        display_present_blank(pid,false) && s3_air72_hold_display(pid);
    console_printf("air72-home-wake: pid=%u front=%u\n",pid,(uint64_t)live);
    if (!live) air72_end_trial();
    bool smc=smc_air72_signal_release();
    home_services_start();
    struct srv_audio_status sound;
    audio_status(&sound);
    console_printf("air72-home-resume: pid=%u smc=%u audio=%u codec=%x subsystem=%x radio_waiting=%u\n",
        pid,(uint64_t)(smc && bcm_battery_started),(uint64_t)sound.state,
        (uint64_t)sound.codec_vendor,(uint64_t)sound.codec_subsystem,(uint64_t)(bcm_state()==BCM_OPEN_HOME));
    home_wake_frames=intel_air72_s3_frames();
    scheduler_desktop_thaw();
}

static _Noreturn void air72_home_trial(void) {
    home_sleep_requested=true;
    __asm__ volatile("cli" ::: "memory");
    bool clean=air_bcm4360_probe(AIR_BCM_TRANSFER);
    __asm__ volatile("sti" ::: "memory");
    if (clean) {
        bcm_controller_run(NULL,NULL,NULL,true);
        if (!bcm_battery_finish()) bcm_home_safe=false;
        if (s3_air72_resume_ticket()) {
            uint64_t total=intel_air72_s3_frames();
            console_printf("air72-home-exit: pid=%u before=%u after=%u clean=%u\n",
                (uint64_t)bcm_home_pid,home_wake_frames,total,(uint64_t)(bcm_home_safe && bcm_job.closed));
        }
    }
    air_bcm4360_result();
    if (!air_bcm4360_retired() || !bcm_home_safe) halt_forever();
    air72_end_trial();
}
