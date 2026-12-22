/* Only the private combined image links this adapter. Keep the native
 * battery supervisor as the sole lifetime owner. The radio must stay
 * parked until that owner's Home has acknowledged its first frame. */
extern int64_t __real_process_lifetime_spawn(uint64_t,const char *,const char *);

static bool connected_exact(const char *s,const char *expected) {
    if(!s)return false;
    while(*s && *s==*expected) { ++s; ++expected; }
    return *s==*expected;
}

int64_t __wrap_process_lifetime_spawn(uint64_t token,const char *path,const char *args) {
    if(bcm_state()!=BCM_OPEN_HOME || scheduler_current_thread_id()!=bcm_job.caller)
        return __real_process_lifetime_spawn(token,path,args);
    if(!token || !connected_exact(path,"/fat/bin/deskd") || !connected_exact(args,"--home-apps"))
        return -1;
#ifdef SRVROS_AIR71_SAVEDCHECK
    const char *home_args="--home-apps --wifi-saved-check";
#elif defined(SRVROS_AIR71_DAILY)
    const char *home_args="--home-apps --wifi-daily";
#else
    const char *home_args="--home-apps --wifi-connected";
#endif
    int64_t pid=__real_process_lifetime_spawn(token,path,home_args);
    bcm_home_ready=pid>0 && process_wait_startup(pid,1000) && !process_exit_status(pid,NULL);
    bcm_job.started=bcm_home_ready;
    bcm_notify(&bcm_job.radio,BCM_RUNNING);
    /* Even a startup timeout must return the real child to its supervisor. */
    return pid;
}

static void air71_connected_foreground(void) {
    if(bcm_job.started)
        connected_clean=battery_home_display_session_run(
            rsdp_request.response?rsdp_request.response->address:NULL,memmap_request.response);
    __atomic_store_n(&connected_done,true,__ATOMIC_RELEASE);
    if(bcm_state()==BCM_OPEN_HOME) {
        /* Refusal before spawn must also release the parked controller. */
        bcm_job.started=false;
        bcm_notify(&bcm_job.radio,BCM_RUNNING);
    }
    console_printf("air71-connected: ready=%u lifetime_clean=%u logger_idle=%u\n",
        (uint64_t)bcm_home_ready,(uint64_t)connected_clean,(uint64_t)!workspace_log_active());
}
