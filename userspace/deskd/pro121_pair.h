/* Automatic diagnostic only. One independent deskfs process. At most one
 * read in flight. The existing desktop loop observes completion and reaps. */
enum { PAIR_BASE=4 };
struct pair_trial {
    struct desk_file_job job;
    uint64_t start[REPEAT_COPIES],sent[REPEAT_COPIES],reply[REPEAT_COPIES];
    uint64_t initial,returned,spawn,created;
    unsigned verified;
    bool opened,retired;
};
static struct pair_trial pairs;
static unsigned pair_yields(unsigned i) {
    return i<PAIR_BASE?0:(i-PAIR_BASE)%4;
}
static bool pair_submit(unsigned i) {
    if(i<PAIR_BASE)return true;
    struct desk_file_job *j=&pairs.job;
    pairs.start[i]=srv_monotonic_us();
    if(!pairs.opened || j->busy ||
       desk_file_job_start(j,DESK_FILE_READ,"/work/srvros-work/.workspace",NULL,0,0,0) ||
       desk_file_job_submit(j)!=1)return false;
    pairs.sent[i]=srv_monotonic_us();
    for(unsigned n=0;n<pair_yields(i);n++)srv_yield();
    return true;
}
static int pair_poll(unsigned completed) {
    if(completed<PAIR_BASE || pairs.retired)return 1;
    struct desk_file_job *j=&pairs.job;
    if(!pairs.opened) {
        pairs.spawn=srv_monotonic_us();
        if(desk_file_job_init(j))return -1;
        pairs.created=srv_monotonic_us();
        pairs.opened=true;
        return 0;
    }
    if(j->busy) {
        int done=desk_file_job_poll(j);
        if(done<=0)return done;
        static const char expected[]="SRVROS-WORKSPACE-V1 8adf57e0\n";
        if(j->response.status!=DESK_FILE_OK || j->response.length!=sizeof(expected)-1 ||
           memcmp(j->incoming,expected,sizeof(expected)-1))return -1;
        pairs.reply[completed-1]=srv_monotonic_us();
        pairs.verified++;
    }
    if(completed!=REPEAT_COPIES)return 1;
    int retired=desk_file_job_retire(j);
    if(retired<=0)return retired;
    pairs.retired=true;
    desk_log("pro121-paired: 1 %llu %llu %llu %llu %u 1\n",
        (unsigned long long)pairs.initial,(unsigned long long)pairs.returned,
        (unsigned long long)pairs.spawn,(unsigned long long)pairs.created,pairs.verified);
    for(unsigned n=PAIR_BASE;n<REPEAT_COPIES;n++)
        desk_log("pro121-attempt: %u %u %llu %llu %llu\n",n,pair_yields(n),
            (unsigned long long)pairs.start[n],(unsigned long long)pairs.sent[n],
            (unsigned long long)pairs.reply[n]);
    return 1;
}
