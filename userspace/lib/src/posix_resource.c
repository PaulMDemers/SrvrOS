#include <errno.h>
#include <srvros/sys.h>
#include <signal.h>
#include <string.h>
#include <sys/resource.h>
#include <unistd.h>

int getrlimit(int resource,struct rlimit *limit) {
    if(!limit) { errno=EFAULT;return -1; }
    struct srv_rlimit value;
    long result=srv_rlimit((uint64_t)resource,0,&value);
    if(result<0) { errno=(int)-result;return -1; }
    *limit=(struct rlimit){value.current,value.maximum};return 0;
}
int getrlimit64(int resource,struct rlimit *limit) { return getrlimit(resource,limit); }
int setrlimit(int resource,const struct rlimit *limit) {
    if(!limit) { errno=EFAULT;return -1; }
    struct srv_rlimit value={limit->rlim_cur,limit->rlim_max};
    long result=srv_rlimit((uint64_t)resource,&value,0);
    if(result<0) { errno=(int)-result;return -1; }
    return 0;
}
int setrlimit64(int resource,const struct rlimit *limit) { return setrlimit(resource,limit); }

static long priority_call(int which,int who,int set,int value) {
    if(which!=PRIO_PROCESS && which!=PRIO_PGRP && which!=PRIO_USER) return -EINVAL;
    if(which!=PRIO_PROCESS) return -EOPNOTSUPP;
    return srv_syscall3(SYS_PROCESS_PRIORITY,who,set,value);
}
int getpriority(int which,int who) {
    long result=priority_call(which,who,0,0);
    if(result<0) {errno=(int)-result;return -1;}
    return (int)result-20;
}
int setpriority(int which,int who,int prio) {
    long result=priority_call(which,who,1,prio < -20 ? -20 : prio > 19 ? 19 : prio);
    if(result<0) {errno=(int)-result;return -1;}
    return 0;
}

int getloadavg(double averages[],int count) {
    if(count<0 || (count && !averages)) {errno=EINVAL;return -1;}
    if(!count) return 0;
    struct srv_cpu_stats stats;
    long result=srv_cpu_stats(0,&stats);
    if(result<0) {errno=(int)-result;return -1;}
    if(count>3) count=3;
    for(int i=0;i<count;i++) averages[i]=(double)stats.load[i]/1000000.0;
    return count;
}

int getrusage(int who, struct rusage *usage) {
    if (usage == 0 || (who != RUSAGE_SELF && who != RUSAGE_CHILDREN && who != RUSAGE_THREAD)) {
        errno = EINVAL;
        return -1;
    }
    struct srv_usage snapshot;
    long result=srv_usage(who,&snapshot);
    if(result<0) { errno=(int)-result;return -1; }
    memset(usage,0,sizeof(*usage));
    usage->ru_utime.tv_sec=(time_t)(snapshot.user_us/1000000);
    usage->ru_utime.tv_usec=(suseconds_t)(snapshot.user_us%1000000);
    usage->ru_stime.tv_sec=(time_t)(snapshot.system_us/1000000);
    usage->ru_stime.tv_usec=(suseconds_t)(snapshot.system_us%1000000);
    usage->ru_maxrss=(long)((snapshot.peak_mapped_bytes+1023)/1024);
    return 0;
}
