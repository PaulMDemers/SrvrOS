/* Automatic diagnostic only. One independent deskfs process. At most one
 * read in flight. The existing desktop loop observes completion and reaps. */
enum { PAIR_BASE=4 };
struct pair_trial {
    struct desk_file_job job;
    uint64_t start[REPEAT_COPIES],sent[REPEAT_COPIES],reply[REPEAT_COPIES];
    uint64_t initial,returned,spawn,created;
    unsigned verified;
    bool opened,retired,listed;
    char paths[REPEAT_COPIES][DESK_FILE_PATH];
    unsigned sizes[REPEAT_COPIES];
};
static struct pair_trial pairs;
static unsigned pair_yields(unsigned i) {
    return i<PAIR_BASE?0:(i-PAIR_BASE)%4;
}
/* Reusing the marker would measure cache hits. Select only the existing
 * bounded trial artifacts. No fixture files are created on native media. */
static bool pair_list(struct desk_file_job *j) {
    unsigned n=PAIR_BASE+3;
    strcpy(pairs.paths[PAIR_BASE],"/work/srvros-work/.workspace");
    strcpy(pairs.paths[PAIR_BASE+1],"/work/srvros-work/README.txt");
    strcpy(pairs.paths[PAIR_BASE+2],"/work/srvros-work/welcome.sh");
    if(j->response.status!=DESK_FILE_OK || j->response.truncated ||
       j->response.count>DESK_FILE_BYTES/sizeof(struct desk_file_entry) ||
       j->response.length!=j->response.count*sizeof(struct desk_file_entry))return false;
    for(unsigned i=0;i<j->response.count && n<REPEAT_COPIES;i++) {
        struct desk_file_entry e;
        memcpy(&e,j->incoming+i*sizeof(e),sizeof(e));
        if(e.directory || !e.size || e.size>4096 || !memchr(e.name,0,sizeof(e.name)) ||
           strncmp(e.name,"trackpad-",9) || strlen(e.name)<29)continue;
        bool valid=true;
        for(unsigned k=9;k<25;k++)if(!strchr("0123456789abcdef",e.name[k]))valid=false;
        const char *ext=e.name+25;
        if(!valid || (strcmp(ext,".req") && strcmp(ext,".done") && strcmp(ext,".txt")))continue;
        snprintf(pairs.paths[n],DESK_FILE_PATH,"/work/srvros-work/%s",e.name);
        for(unsigned k=PAIR_BASE;k<n;k++)if(!strcmp(pairs.paths[k],pairs.paths[n]))return false;
        pairs.sizes[n++]=(unsigned)e.size;
    }
    return n==REPEAT_COPIES;
}
static bool pair_submit(unsigned i) {
    if(i<PAIR_BASE)return true;
    struct desk_file_job *j=&pairs.job;
    pairs.start[i]=srv_monotonic_us();
    if(!pairs.opened || j->busy ||
       desk_file_job_start(j,DESK_FILE_READ,pairs.paths[i],NULL,0,0,0) ||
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
        if(desk_file_job_start(j,DESK_FILE_LIST,"/work/srvros-work",NULL,0,0,0))return -1;
        return 0;
    }
    if(j->busy) {
        int done=desk_file_job_poll(j);
        if(done<=0)return done;
        if(!pairs.listed) {
            pairs.listed=pair_list(j);
            return pairs.listed?0:-1;
        }
        static const char expected[]="SRVROS-WORKSPACE-V1 8adf57e0\n";
        unsigned size=pairs.sizes[completed-1];
        if(j->response.status!=DESK_FILE_OK || !j->response.length || j->response.length>4096 ||
           (size && j->response.length!=size))return -1;
        if(completed==PAIR_BASE+1 && (j->response.length!=sizeof(expected)-1 ||
           memcmp(j->incoming,expected,sizeof(expected)-1)))return -1;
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
