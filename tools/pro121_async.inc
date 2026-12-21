/* Linux-only producer. Each job is published by post/wait, the signal
 * handler only notifies, and only the inspection thread touches the VMM.
 * One signal in flight avoids relying on queued delivery of SIGUSR1. */
enum { MAX_ROUNDS=4, BATCHES=MAX_ROUNDS+1, COMPETE_VA=0x10000 };
struct mapping_batch {
    uint64_t epoch,serial,first,second;
    unsigned sequence;
    bool cancel;
};
static struct {
    pthread_t owner,producer;
    sem_t start,ready,delivered;
    struct sigaction previous;
    sigset_t mask;
    struct mapping_batch job,reply,queue[BATCHES];
    unsigned received,extra,served,denied,stale,collisions;
    bool enabled,inflight,stop,storm,cancelling;
} inbox;
static void notify_owner(int signo) {
    int saved=errno;
    (void)signo;
    sem_post(&inbox.delivered);
    errno=saved;
}
static void await_notice(sem_t *event) {
    struct timespec until;
    assert(!clock_gettime(CLOCK_REALTIME,&until));
    until.tv_sec+=10;
    int status;
    do status=sem_timedwait(event,&until); while(status && errno==EINTR);
    assert(!status);
}
static void *post_competitors(void *unused) {
    (void)unused;
    for(;;) {
        int status;
        do status=sem_wait(&inbox.start); while(status && errno==EINTR);
        assert(!status);
        if(inbox.stop)return NULL;
        struct mapping_batch b=inbox.job;
        b.first=RAM_FIRST+0x10000ull+b.sequence*8192ull;
        b.second=b.first+4096;
        if(b.sequence==2)--b.epoch; /* superseded while queued */
        b.cancel=inbox.cancelling && b.sequence==3;
        inbox.reply=b;
        assert(!pthread_kill(inbox.owner,SIGUSR1));
        assert(!sem_post(&inbox.ready));
    }
}
static void start_producer(void) {
    inbox.owner=pthread_self();
    inbox.storm=!strcmp(window.fault,"async-storm");
    inbox.cancelling=!strcmp(window.fault,"async-cancel");
    assert(!sem_init(&inbox.start,0,0) && !sem_init(&inbox.ready,0,0) &&
           !sem_init(&inbox.delivered,0,0));
    struct sigaction action={.sa_handler=notify_owner};
    sigemptyset(&action.sa_mask);
    assert(!sigaction(SIGUSR1,&action,&inbox.previous));
    sigset_t signals;
    sigemptyset(&signals);
    sigaddset(&signals,SIGUSR1);
    assert(!pthread_sigmask(SIG_UNBLOCK,&signals,&inbox.mask));
    assert(!pthread_create(&inbox.producer,NULL,post_competitors,NULL));
}
static void submit_interrupt(void) {
    assert(!inbox.inflight && inbox.received<BATCHES);
    inbox.inflight=true;
    inbox.job=(struct mapping_batch){.epoch=window.epoch,.serial=window.serial,
                                     .sequence=inbox.received+1};
    assert(!sem_post(&inbox.start));
}
static void consume_interrupt(void) {
    assert(inbox.inflight);
    await_notice(&inbox.delivered);
    await_notice(&inbox.ready);
    assert(inbox.reply.sequence==inbox.received+1);
    inbox.queue[inbox.received++]=inbox.reply;
    inbox.inflight=false;
    schedule.pending=true;
    ++schedule.requests;
    if(window.busy || window.changing)++schedule.deferred;
    if(inbox.reply.cancel)schedule.cancel=true;
}
static void async_event(enum pause_point point) {
    if(point==MAPPED)submit_interrupt();
    if(point==HALF_READ)consume_interrupt();
    if(point==FIRST_PEER && (inbox.received<MAX_ROUNDS || inbox.storm)) {
        assert(schedule.suspended && !window.busy && !window.translation);
        submit_interrupt();
    }
    if(point==RETURNED && inbox.inflight)consume_interrupt();
}
/* One mapping shared by competing batches. A losing or obsolete
 * request cannot release it, even after the address has been reused. */
static bool release_mapping(struct mapping_batch owner,struct mapping_batch request) {
    uint64_t pa=0;
    return owner.sequence==request.sequence && owner.first==request.first &&
        request.epoch==window.epoch && request.serial==window.serial &&
        resumable(schedule.saved) &&
        vmm_virt_to_phys_in_space(root,COMPETE_VA,&pa) && pa==owner.first &&
        vmm_unmap_page_in_space(root,COMPETE_VA,&pa) && pa==owner.first;
}
static bool drain_competitors(void) {
    if(!resumable(schedule.saved) || schedule.pending || inbox.inflight)return false;
    struct mapping_batch winner={0};
    uint64_t pa=0;
    for(unsigned i=0;i<inbox.received;i++) {
        struct mapping_batch b=inbox.queue[i];
        if(b.epoch!=window.epoch || b.serial!=window.serial) {
            ++inbox.stale;
            continue;
        }
        bool mapped=vmm_map_page_in_space(root,COMPETE_VA,b.first,VMM_PAGE_NO_EXECUTE);
        if(!winner.sequence) {
            if(!mapped)return false;
            winner=b;
            ++inbox.served;
        } else {
            if(mapped || release_mapping(winner,b))return false;
            ++inbox.collisions;
        }
        if(vmm_map_page_in_space(root,WINDOW_VA,b.second,VMM_PAGE_NO_EXECUTE) ||
           vmm_map_page_in_space(root,COMPETE_VA+4096,ggtt,VMM_PAGE_WRITABLE) ||
           vmm_map_page_in_space(root,COMPETE_VA+4096,ring_data,VMM_PAGE_WRITABLE) ||
           !vmm_virt_to_phys_in_space(root,COMPETE_VA,&pa) || pa!=winner.first ||
           !resumable(schedule.saved))return false;
        inbox.denied+=3;
    }
    if(inject("async-cleanup")) {
        assert(vmm_unmap_page_in_space(root,COMPETE_VA,&pa) && pa==winner.first);
        assert(vmm_map_page_in_space(root,COMPETE_VA,winner.second,VMM_PAGE_NO_EXECUTE));
    }
    return winner.sequence && release_mapping(winner,winner) &&
        !vmm_virt_to_phys_in_space(root,COMPETE_VA,&pa) && vacant_window();
}
static void stop_producer(void) {
    assert(!inbox.inflight);
    inbox.stop=true;
    assert(!sem_post(&inbox.start) && !pthread_join(inbox.producer,NULL));
    assert(!pthread_sigmask(SIG_SETMASK,&inbox.mask,NULL));
    assert(!sigaction(SIGUSR1,&inbox.previous,NULL));
    assert(!sem_destroy(&inbox.start) && !sem_destroy(&inbox.ready) &&
           !sem_destroy(&inbox.delivered));
    printf("Async signals=%u repeated=%u served=%u protected_refusals=%u stale=%u collisions=%u\n",
           inbox.received,inbox.extra,inbox.served,inbox.denied,inbox.stale,inbox.collisions);
}
