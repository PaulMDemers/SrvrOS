/* The foreground thread owns init, deskd, display and workspace lifetime.
 * The controller owns PCI, STA and the Wi-Fi command stream. In particular
 * it never runs as an I/O service or starts processes from a STA stack.
 * Only one side can advance each phase. Both wait queues outlive the job. */
enum bcm_phase {
    BCM_OFF, BCM_STARTING, BCM_OPEN_HOME, BCM_RUNNING, BCM_CLOSE_HOME,
    BCM_CLOSED, BCM_DONE, BCM_SUSPENDING
};
static struct {
    enum bcm_phase phase;
    struct scheduler_wait_queue foreground,radio;
    uint64_t caller,owner;
    bool started,closed,client;
    uint8_t *pmk,*nonce,*next;
} bcm_job;

static enum bcm_phase bcm_state(void) {
    return __atomic_load_n(&bcm_job.phase,__ATOMIC_ACQUIRE);
}

static bool bcm_changed(void *previous) {
    return bcm_state()!=*(enum bcm_phase *)previous;
}

static void bcm_wait_change(struct scheduler_wait_queue *queue,enum bcm_phase previous) {
    while(!bcm_changed(&previous))
        if(!scheduler_wait(queue,bcm_changed,&previous))scheduler_yield();
}

static void bcm_notify(struct scheduler_wait_queue *queue,enum bcm_phase next) {
    __atomic_store_n(&bcm_job.phase,next,__ATOMIC_RELEASE);
    scheduler_wake_all(queue);
}

#ifdef SRVROS_AIR72_S3_HOME
static bool air72_link_seen;
static uint64_t air72_after_sleep;

/* The controller reaches this rendezvous only after its network worker
 * has stopped and the PCI function has relinquished DMA. Only the
 * foreground may freeze user tasks or park the workspace. */
static bool air72_radio_park(void) {
    if(!home_sleep_requested || !bcm_job.started ||
       bcm_state()!=BCM_RUNNING || scheduler_current_thread_id()!=bcm_job.owner)return false;
    uint64_t next=air72_after_sleep+1;
    bcm_notify(&bcm_job.foreground,BCM_SUSPENDING);
    bcm_wait_change(&bcm_job.radio,BCM_SUSPENDING);
    return bcm_state()==BCM_RUNNING && air72_after_sleep==next;
}
static void air72_notify_link(void) {
    /* This callback runs in the connected loop after the lease worker
     * starts. Wake the foreground once. Never do USB I/O on the STA stack. */
    if(home_sleep_requested && air72_after_sleep && !__atomic_load_n(&air72_link_seen,__ATOMIC_RELAXED)) {
        __atomic_store_n(&air72_link_seen,true,__ATOMIC_RELEASE);
        scheduler_wake_all(&bcm_job.foreground);
    }
}

static bool air72_link_or_close(void *unused) {
    (void)unused;
    return bcm_state()!=BCM_RUNNING || __atomic_load_n(&air72_link_seen,__ATOMIC_ACQUIRE);
}

static void air72_wait_link(void) {
    while(!air72_link_or_close(NULL))
        if(!scheduler_wait(&bcm_job.foreground,air72_link_or_close,NULL))scheduler_yield();
    if(!__atomic_load_n(&air72_link_seen,__ATOMIC_ACQUIRE))return;
    /* The normal phase waiter still owns teardown, even if this optional
     * snapshot loses an I/O race or the user exits immediately. */
    console_write("air72-link: worker=1 connected=1\n");
    if(!workspace_log_s3_checkpoint(S3_WORKSPACE_LINK))
        console_write("air72-link: checkpoint unavailable\n");
    else
        (void)air_bcm4360_confirm_sleep_link(air72_after_sleep+1);
}
#endif

static bool bcm_is_owner(void) {
    return bcm_job.owner && bcm_job.owner!=bcm_job.caller &&
        scheduler_current_thread_id()==bcm_job.owner;
}

bool air_bcm4360_home_start(void) {
    if(!bcm_is_owner() || bcm_state()!=BCM_STARTING)return false;
    bcm_notify(&bcm_job.foreground,BCM_OPEN_HOME);
    bcm_wait_change(&bcm_job.radio,BCM_OPEN_HOME);
    return bcm_state()==BCM_RUNNING && bcm_job.started;
}

bool air_bcm4360_home_stop(void) {
    if(!bcm_is_owner() || bcm_state()!=BCM_RUNNING)return false;
    bcm_notify(&bcm_job.foreground,BCM_CLOSE_HOME);
    bcm_wait_change(&bcm_job.radio,BCM_CLOSE_HOME);
    return bcm_state()==BCM_CLOSED && bcm_job.closed;
}

bool air_bcm4360_packet_owner(uint64_t supervisor,uint64_t worker) {
    return bcm_state()==BCM_RUNNING && bcm_job.started && supervisor==bcm_job.owner &&
        worker && worker!=bcm_job.caller && worker!=supervisor;
}

static void bcm_radio_main(void *arg) {
#ifndef SRVROS_BCM4360_MODEL
    /* Guarded STA entry requires IRQs masked. Its watchdog enables them
     * only around the bounded call. Keep the final wake and exit together. */
    __asm__ volatile("cli" ::: "memory");
#endif
    bcm_job.owner=scheduler_current_thread_id();
    if(arg==&bcm_job && bcm_state()==BCM_STARTING && bcm_is_owner()) {
        if(!bcm_job.pmk && !bcm_job.nonce && !bcm_job.next && bcm_job.client)
            air_bcm4360_personal(false);
        else air_bcm4360_prove(bcm_job.pmk,bcm_job.nonce,true,bcm_job.next,bcm_job.client);
    }
    bcm_job.pmk=bcm_job.nonce=bcm_job.next=NULL;
    bcm_notify(&bcm_job.foreground,BCM_DONE);
}

#ifdef SRVROS_AIR71_CONNECTED
#include "air71_connected.inc"
#endif

/* The caller retains its input storage until the controller returns
 * ownership. No timeout may abandon a live controller or a DMA grant. */
static void bcm_controller_run(uint8_t pmk[32],uint8_t nonce[32],uint8_t *next,bool client) {
    uint64_t caller=scheduler_current_thread_id();
    bool spawned=false;
    if(caller && bcm_state()==BCM_OFF) {
        bcm_job.caller=caller;
        bcm_job.pmk=pmk;bcm_job.nonce=nonce;bcm_job.next=next;bcm_job.client=client;
        __atomic_store_n(&bcm_job.phase,BCM_STARTING,__ATOMIC_RELEASE);
        spawned=scheduler_spawn("bcm4360",bcm_radio_main,&bcm_job);
        if(!spawned) {
            bcm_job.pmk=bcm_job.nonce=bcm_job.next=NULL;
            __atomic_store_n(&bcm_job.phase,BCM_DONE,__ATOMIC_RELEASE);
        }
    }
    if(spawned) {
        bcm_wait_change(&bcm_job.foreground,BCM_STARTING);
        if(bcm_state()==BCM_OPEN_HOME) {
            bcm_job.started=bcm_desktop_start();
#ifdef SRVROS_AIR71_CONNECTED
#ifdef SRVROS_AIR71_SAVED
            if(bcm_job.started)air71_battery_tables("preflight");
#endif
            air71_connected_foreground();
#ifdef SRVROS_AIR71_SAVED
            air71_battery_tables("retired");
#endif
#else
            bcm_notify(&bcm_job.radio,BCM_RUNNING);
#endif
#ifdef SRVROS_AIR61_WIFI
            if(bcm_job.started)air61_wifi_foreground();
#elif defined(SRVROS_AIR62_WIFI) || defined(SRVROS_PRO112_WIFI)
            if(bcm_job.started)haswell_wifi_foreground();
#endif
#ifdef SRVROS_AIR72_S3_HOME
            if(home_sleep_requested && bcm_job.started) {
                if(air72_after_sleep)air72_wait_link();
                for(;;) {
                    bcm_wait_change(&bcm_job.foreground,BCM_RUNNING);
                    if(bcm_state()!=BCM_SUSPENDING)break;
                    air72_home_suspend();
                    ++air72_after_sleep;
                    __atomic_store_n(&air72_link_seen,false,__ATOMIC_RELEASE);
                    bcm_notify(&bcm_job.radio,BCM_RUNNING);
                    air72_wait_link();
                }
            }
#endif
            bcm_wait_change(&bcm_job.foreground,BCM_RUNNING);
        }
        if(bcm_state()==BCM_CLOSE_HOME) {
            bcm_job.closed=bcm_desktop_stop();
            bcm_notify(&bcm_job.radio,BCM_CLOSED);
            bcm_wait_change(&bcm_job.foreground,BCM_CLOSED);
        }
    }
    if(pmk)bcm_forget(pmk,32);
    if(nonce)bcm_forget(nonce,32);
    if(next)bcm_forget(next,32);
    console_printf("air-bcm4360: controller=%u distinct=%u started=%u closed=%u returned=%u\n",
        (uint64_t)spawned,(uint64_t)(spawned && bcm_job.owner && bcm_job.owner!=caller),
        (uint64_t)bcm_job.started,(uint64_t)bcm_job.closed,(uint64_t)(spawned && bcm_state()==BCM_DONE));
}
