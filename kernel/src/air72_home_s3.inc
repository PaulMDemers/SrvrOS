/* Two attended sleeps from connected Home. The radio controller is
 * blocked between fully retired and fresh connection generations. */
#include "drivers/smc_air72_sleep.h"
extern bool workspace_log_s3_park_checkpoint(void);
extern void s3_air72_abort_repeat(uint64_t ticket);
extern bool s3_air72_rearm(uint64_t pid);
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
    /* The first wake already requires the platform reset sequence,
     * including a refusal after consuming its mount ticket. */
    if (home_wake_frames || s3_air72_resume_ticket()) s3_air72_finish_session();
    arch_reboot_unattended();
    halt_forever();
}

/* Keep the known foreground and kernel address space through the
 * read-only USB handoff and remount. Do not start a poller or wait for
 * another task while the panel is down. */
static struct block_device *home_sleep_disk;
static uint64_t home_sleep_thread;

static void air72_home_halted(void) {
    air72_arm_with_usb_halted();
    /* Only a pre-entry refusal can return without a wake ticket. The
     * generic USB fallback cannot reuse the first wake's retired slots. */
    if (home_wake_frames && !s3_air72_resume_ticket())
        s3_air72_abort_repeat(home_park_ticket);
}

static bool air72_home_dark(void) {
    if (!s3_air72_hold_display(bcm_home_pid) || !workspace_sleep_parked(home_park_ticket)) return false;
    home_sleep_disk=block_parent(workspace_parked_device());
    home_sleep_thread=scheduler_current_thread_id();
    if (!home_sleep_disk || !home_sleep_thread || home_sleep_thread!=bcm_job.caller) return false;
    s3_air72_progress(1);
    bool usb=xhci_sleep_rehearse(home_sleep_disk,air72_home_halted,XHCI_SLEEP_RESET);
    uint64_t ticket=s3_air72_resume_ticket();
    if (!usb || !ticket) {
        if (!ticket && usb && workspace_sleep_parked(home_park_ticket))
            (void)workspace_sleep_reopen(home_park_ticket);
        air72_end_trial();
    }
    bool same=home_sleep_thread==scheduler_current_thread_id() && !scheduler_s3_parked() &&
        !scheduler_io_active() && s3_air72_hold_display(bcm_home_pid);
    bool mounted=same && ticket>home_park_ticket && workspace_sleep_parked(ticket) &&
        block_parent(workspace_parked_device())==home_sleep_disk && workspace_sleep_reopen(ticket) &&
        workspace_active() && workspace_references_disk(home_sleep_disk) && !workspace_sleep_parked(ticket);
    console_printf("s3-workspace: same_task=%u generation=%u mounted=%u\n",
        (uint64_t)same,ticket,(uint64_t)mounted);
    if (!mounted) air72_end_trial();
    console_write("air72-s3: kernel_resumed=1 scheduler=1 workspace=1\n");
    if (!workspace_log_s3_checkpoint(S3_WORKSPACE_RETURN)) air72_end_trial();

    bool devices=s3_air72_home_devices();
    console_printf("air72-pci-return: ready=%u\n",(uint64_t)devices);
    if (!workspace_log_s3_checkpoint(S3_WORKSPACE_PCI)) air72_end_trial();
    return devices;
}

/* Compare identical work on the parked Home CPU, outside the sleep
 * interval. No clock, power or cache policy is changed by this probe. */
#include <srvros/x86_cache.h>
static uint64_t air72_read_msr(uint32_t reg) {
    uint32_t lo,hi;
    __asm__ volatile("rdmsr":"=a"(lo),"=d"(hi):"c"(reg):"memory");
    return ((uint64_t)hi<<32)|lo;
}

static void air72_home_cost(const char *phase) {
    struct x86_cache_snapshot cache={0};
    bool equal=intel_cache_probe_context(&cache);
    if (cache.cpu.signature!=0x306d4 || cache.cpu.vendor[0]!=0x756e6547 ||
        cache.cpu.vendor[1]!=0x49656e69 || cache.cpu.vendor[2]!=0x6c65746e ||
        !(cache.cpu.features&(1u<<5))) return;
    uint32_t a,b,c,d;
    __asm__ volatile("cpuid":"=a"(a),"=b"(b),"=c"(c),"=d"(d):"a"(1),"c"(0));
    if ((c&(1u<<31)) || !(c&(1u<<7)) || !(d&(1u<<22))) return;
    uint64_t target=air72_read_msr(0x199), modulation=air72_read_msr(0x19a);
    uint32_t smi=air72_read_msr(0x34);
    uint64_t value=1;
    volatile uint64_t scratch[64]={0};
    uint64_t begin=timer_monotonic_us();
    for (unsigned i=0;i<32768;i++)
        __asm__ volatile("imulq $17,%0,%0":"+r"(value));
    uint64_t math=timer_monotonic_us();
    for (unsigned i=0;i<4096;i++) scratch[i&63]+=value;
    uint64_t memory=timer_monotonic_us();
    for (unsigned i=0;i<64;i++) (void)timer_monotonic_us();
    uint64_t end=timer_monotonic_us();
    uint32_t delta=(uint32_t)air72_read_msr(0x34)-smi;
    uint64_t status=air72_read_msr(0x198);
    console_printf("air72-cost: phase=%s cache=%u sample=%u cr0=%x pat=%x def=%x target=%x status=%x modulation=%x smi=%u delta=%u math_us=%u memory_us=%u clock_us=%u\n",
        phase,(uint64_t)equal,(uint64_t)cache.status,cache.cpu.cr0,cache.pat,cache.def_type,
        target,status,modulation,(uint64_t)smi,(uint64_t)delta,math-begin,memory-math,end-memory);
}

static void air72_home_suspend(void) {
    uint64_t start=timer_monotonic_us();
    uint64_t pid=bcm_home_pid;
    struct air72_power_sample before={0};
    int keyboard=-1;
    bool held=false;
    while (home_attached && bcm_home_ready && bcm_state()==BCM_SUSPENDING &&
           bcm_job.caller==scheduler_current_thread_id() && bcm_job.owner &&
           timer_monotonic_us()-start<10000000 && bcm_desktop_turn()) {
        if (!gui_server_is_owner(pid) ||
            !workspace_suspend_ready() || !scheduler_home_hold()) continue;
        /* Keep users frozen from the last completed keyboard command
         * until restore. Only kernel workers run while settling LKSB. */
        while (bcm_battery_started && !smc_air72_sleep_ready() &&
               timer_monotonic_us()-start<10000000 && bcm_desktop_turn()) {}
        if (bcm_battery_started && smc_air72_sleep_ready() && air72_light_park(&keyboard)) {
            do {
                held=smc_air72_sleep_hold(&before);
            } while (!held && timer_monotonic_us()-start<10000000 && bcm_desktop_turn());
        }
        break;
    }
    if (held && s3_air72_resume_ticket()) {
        uint64_t frames=intel_air72_s3_frames();
        console_printf("air72-home-continue: pid=%u before=%u after=%u\n",pid,home_wake_frames,frames);
        if (frames<=home_wake_frames) air72_end_trial();
    }
    console_printf("air72-home-park: pid=%u frozen=%u\n",pid,(uint64_t)held);
    console_printf("air72-smc-park: epoch=%u generation=%u fan=%u lid=%u\n",
        before.epoch,before.generation,before.fan,before.lid);
    console_printf("air72-keyboard-park: level=%d dark=%u\n",(int64_t)keyboard,(uint64_t)held);
    bool quiet=held && audio_air72_park();
    console_printf("air72-audio-park: quiet=%u\n",(uint64_t)quiet);
    if (!quiet || !xhci_air72_park_input() || !workspace_log_s3_prepare(false))
        air72_end_trial();
    if (s3_air72_resume_ticket()) {
        /* The kernel-root and DMA mapping checks require IRQ exclusion. */
        __asm__ volatile("cli" ::: "memory");
        bool ready=s3_air72_rearm(pid);
        __asm__ volatile("sti" ::: "memory");
        console_printf("air72-rearm: pid=%u ready=%u\n",pid,(uint64_t)ready);
        if (!ready || !workspace_log_s3_park_checkpoint()) air72_end_trial();
    }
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
    air72_home_cost("before");
    bool restored=intel_air72_s3_cycle(air72_home_dark);
    if (restored) air72_home_cost("wake");
    __asm__ volatile("sti" ::: "memory");
    intel_air72_s3_report();
    if (!s3_air72_resume_ticket() && workspace_sleep_parked(home_park_ticket))
        (void)workspace_sleep_reopen(home_park_ticket);
    bool live=restored && s3_air72_hold_display(pid) && !process_exit_status(pid,NULL) &&
        display_present_blank(pid,false) && s3_air72_hold_display(pid);
    console_printf("air72-home-wake: pid=%u front=%u\n",pid,(uint64_t)live);
    if (!workspace_log_s3_checkpoint(S3_WORKSPACE_PANEL) || !live) air72_end_trial();
    bool input=s3_air72_hold_display(pid) && s3_attach_input(home_sleep_disk);
    console_printf("air72-input: keyboard_trackpad=%u\n",(uint64_t)input);
    if (!workspace_log_s3_checkpoint(S3_WORKSPACE_INPUT) || !input) air72_end_trial();
    __asm__ volatile("cli" ::: "memory");
    bool owned=s3_air72_hold_display(pid);
    bool wlan=owned && air_bcm4360_resume_card();
    __asm__ volatile("sti" ::: "memory");
    if (!owned) console_write("air72-radio-stop: gate=display\n");
    console_write(wlan?"air72-wlan: silicon=1 master=0\n":"air72-wlan: silicon=0\n");
    if (!wlan) air72_end_trial();
    bool audio=audio_air72_restore();
    console_printf("air72-audio-restore: retained=%u\n",(uint64_t)audio);
    if (!audio) air72_end_trial();
    struct air72_power_sample after={0};
    bool smc=smc_air72_sleep_resume();
    uint64_t wait=timer_monotonic_us();
    while (smc && !smc_air72_sleep_sample(&after))
        smc=timer_monotonic_us()-wait<5000000 && bcm_desktop_turn();
    console_printf("air72-smc-fresh: epoch=%u generation=%u fan=%u lid=%u\n",
        after.epoch,after.generation,after.fan,after.lid);
    if (!smc || after.epoch!=before.epoch+1 || after.generation<=before.generation)
        air72_end_trial();
    bool keys=air72_light_resume(keyboard);
    console_printf("air72-keyboard-wake: level=%d restored=%u\n",
        (int64_t)smc_air62_slider(-1),(uint64_t)keys);
    if (!keys) air72_end_trial();
    struct srv_audio_status sound;
    audio_status(&sound);
    console_printf("air72-home-resume: pid=%u smc=%u audio=%u codec=%x subsystem=%x radio_waiting=%u\n",
        pid,(uint64_t)(smc && bcm_battery_started),(uint64_t)sound.state,
        (uint64_t)sound.codec_vendor,(uint64_t)sound.codec_subsystem,(uint64_t)(bcm_state()==BCM_SUSPENDING));
    if (!workspace_log_s3_checkpoint(S3_WORKSPACE_SERVICES)) air72_end_trial();
    home_wake_frames=intel_air72_s3_frames();
    scheduler_desktop_thaw();
}

static _Noreturn void air72_home_trial(void) {
    home_sleep_requested=true;
    xhci_set_trackpad_pointer(true);
    xhci_set_trackpad_gestures(true);
    uint64_t hold=workspace_mount_hold_acquire();
    bool input=hold && xhci_air72_start_input() && workspace_mount_hold_valid(hold);
    if (hold && !workspace_mount_hold_release(hold)) input=false;
    console_printf("air72-input-start: keyboard_trackpad=%u\n",(uint64_t)input);
    if (!input) air72_end_trial();
    __asm__ volatile("cli" ::: "memory");
    bool clean=air_bcm4360_probe(AIR_BCM_TRANSFER);
    __asm__ volatile("sti" ::: "memory");
    if (clean && air_bcm4360_arm_sleep(air72_radio_park,2)) {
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
