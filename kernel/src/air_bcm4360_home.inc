/* The dedicated image owns the boot log. Start user address spaces only
 * after the diagnostic has checked the sole root and mapped both BARs.
 * No bus mastering or STA callback may overlap desktop startup/teardown. */
static int64_t bcm_home_pid;
static bool bcm_home_opened,bcm_home_ready,bcm_home_safe=true;

bool air_bcm4360_home_start(void) {
    __asm__ volatile("sti":::"memory");
    console_write("BCM4360  Opening Home and Settings. Wi-Fi check runs automatically.\n");
    console_sync();
    if(boot_system_init_mode(home_options,true,true)) {
        /* Init emits console output after the first sync. Drain those
         * updates before handing exclusive access to the display driver. */
        bool synced=console_sync();
        bcm_home_opened=home_open();
        console_printf("air-bcm4360: home_display=%u console_sync=%u\n",
            (uint64_t)home_attached,(uint64_t)synced);
        if(bcm_home_opened && home_attached) {
            bcm_home_pid=process_spawn_background_elf_args_quiet("/fat/bin/deskd","--home-wifi-check");
            bcm_home_ready=bcm_home_pid>0 && process_wait_startup(bcm_home_pid,1000);
        }
    }
    __asm__ volatile("cli":::"memory");
    return bcm_home_ready && !process_exit_status(bcm_home_pid,NULL);
}

static bool bcm_home_due(void *arg) {
    return timer_ticks()>=*(const uint64_t *)arg;
}

bool air_bcm4360_home_turn(void) {
    static struct scheduler_wait_queue wait;
    uint64_t tick=timer_ticks()+1;
    if(!scheduler_wait_timeout(&wait,bcm_home_due,&tick,tick))scheduler_yield();
    return bcm_home_pid>0 && !process_exit_status(bcm_home_pid,NULL);
}

/* Run the ordinary client syscalls off the compositor thread. The
 * supervisor never calls STA here. The worker alone polls the link. */
bool air_bcm4360_home_http(unsigned cycle) {
    const char *dir=workspace_log_directory();
    if(!dir || !*dir || (cycle!=1 && cycle!=2))return false;
    char args[128]="--air-home-http 1 ";
    unsigned used=sizeof("--air-home-http 1 ")-1;
    args[used-2]=(char)('0'+cycle);
    while(*dir && used<sizeof args-1)args[used++]=*dir++;
    if(*dir)return false;
    args[used]=0;
    uint64_t start=timer_monotonic_us();
    int64_t pid=process_spawn_background_elf_args_quiet("/init",args);
    uint64_t deadline=start+(cycle==1?55000000:18000000),status=UINT64_MAX;
    while(pid>0 && !process_exit_status(pid,NULL) && timer_monotonic_us()<deadline)
        if(!air_bcm4360_home_turn())break;
    if(pid>0 && !process_exit_status(pid,NULL))process_kill_pid(pid);
    bool done=pid>0 && process_wait(pid,&status,false)==pid;
    console_printf("air-home-wifi: http_client=%u exited=%u status=%u\n",
        (uint64_t)(pid>0),(uint64_t)done,status);
    uint64_t span=timer_monotonic_us()-start;
    bool ok=done && !status && (cycle!=1 || span>=30000000);
    console_printf("air-home-wifi: file_cycle=%u verified=%u span_us=%u\n",
        (uint64_t)cycle,(uint64_t)(ok?(cycle==1?7:1):0),span);
    return ok;
}

bool air_bcm4360_home_stop(void) {
    __asm__ volatile("sti":::"memory");
    uint64_t deadline=timer_monotonic_us()+40000000,status=UINT64_MAX;
    while(bcm_home_pid>0 && !process_exit_status(bcm_home_pid,NULL) &&
          timer_monotonic_us()<deadline)air_bcm4360_home_turn();
    bool exited=bcm_home_pid>0 && process_exit_status(bcm_home_pid,NULL) &&
        process_wait(bcm_home_pid,&status,false)==bcm_home_pid;
    bcm_home_safe=(bcm_home_pid<=0 || exited) && (!bcm_home_opened || home_close());
    if(bcm_home_safe)console_set_framebuffer_muted(false);
    console_printf("air-bcm4360: desktop_ready=%u exited=%u status=%u display_closed=%u\n",
        (uint64_t)bcm_home_ready,(uint64_t)exited,status,(uint64_t)bcm_home_safe);
    __asm__ volatile("cli":::"memory");
    return bcm_home_safe && bcm_home_ready && exited && !status;
}
