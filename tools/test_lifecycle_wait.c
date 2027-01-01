#define _GNU_SOURCE
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <stdatomic.h>
#include <errno.h>
#include <unistd.h>
#include <time.h>
#include <srvros/desk_launch_owner.h>
#include <srvros/desktop_apps.h>
#undef DESK_CACHE_BYTES
#define DESK_CACHE_BYTES (280u*240u*4u)
#define DESK_CAPTURE_PATH 160
struct loop_trace { unsigned samples; };
struct operation_trace { unsigned value; };
struct desk_capture_job { int busy,reader,writer;uint64_t pid,retiring_pid,reap_us,cleanup_us;uint32_t *pixels; };
static atomic_uint waits,wakes,sleeps,allocations,frees,launches,reports,closes,polls,hold_child;
static unsigned create_calls,fail_create;
static uint32_t storage[4];
static pthread_t ui_thread;
static atomic_uint launch_logs,hold_launch_log;
static atomic_uint reap_calls,hold_reap;
static atomic_uint prepare_calls,hold_prepare;
static void nap(void);
static atomic_uint console_calls,hold_console;
void srv_puts(const char *text) {
    assert(!pthread_equal(pthread_self(),ui_thread) && !strcmp(text,"retained UI log\n"));
    atomic_fetch_add(&console_calls,1);
    while(atomic_load(&hold_console))nap();
}
static atomic_uint kill_calls,hold_kill,kill_logs;
long srv_kill(int64_t pid) {
    assert(pid==55 && !pthread_equal(pthread_self(),ui_thread));
    atomic_fetch_add(&kill_calls,1);
    while(atomic_load(&hold_kill))nap();
    return -7;
}
static void life_terminate_log(uint64_t pid,uint64_t elapsed,long result) {
    (void)elapsed;assert(pid==55 && result==-7 && !pthread_equal(pthread_self(),ui_thread));
    atomic_fetch_add(&kill_logs,1);
}

static void life_launch_log(int application,int64_t pid,uint64_t elapsed) {
    (void)elapsed;
    assert(application==1 && pid==42 && !pthread_equal(pthread_self(),ui_thread));
    atomic_fetch_add(&launch_logs,1);
    while(atomic_load(&hold_launch_log))nap();
}
static void nap(void) { struct timespec t={0,1000000};nanosleep(&t,NULL); }
long srv_wait(uint64_t pid,uint64_t *status,uint64_t flags) {
    assert(pid==77 && !flags && !pthread_equal(pthread_self(),ui_thread));
    atomic_fetch_add(&reap_calls,1);
    while(atomic_load(&hold_reap))nap();
    *status=9;return (long)pid;
}
static int desk_capture_job_prepare(struct desk_capture_job *j,uint32_t width,uint32_t height,const char *path) {
    assert(!j->busy && width==280 && height==240 && !strcmp(path,"/test.bmp"));
    assert(!pthread_equal(pthread_self(),ui_thread));atomic_fetch_add(&prepare_calls,1);
    while(atomic_load(&hold_prepare))nap();
    *j=(struct desk_capture_job){.busy=1,.reader=3,.writer=4,.pid=9,.pixels=storage};return 0;
}
long srv_monotonic_us(void) { struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return (uint64_t)t.tv_sec*1000000+t.tv_nsec/1000; }
long srv_sleep_ticks(uint64_t ticks) { assert(ticks==1);atomic_fetch_add(&sleeps,1);nap();return 0; }
static uint32_t *desk_pixels_alloc(unsigned w,unsigned h) { assert(w==280 && h==240);atomic_fetch_add(&allocations,1);return storage; }
static void desk_pixels_free(uint32_t *p,unsigned w,unsigned h) { assert(p==storage && w==280 && h==240);atomic_fetch_add(&frees,1); }
long srv_exec(const struct srv_exec_request *r) { (void)r;assert(!"started worker must use its launch owner");return -1; }
static void loop_trace_report(struct loop_trace *t,int final) { assert(t->samples==1 && !final);atomic_fetch_add(&reports,1); }
static void operation_trace_report(struct operation_trace *t,int final) { assert(t->value==7 && !final); }
static void desk_capture_job_close(struct desk_capture_job *j) { atomic_fetch_add(&closes,1);j->busy=0;j->retiring_pid=j->pid;j->pid=0;j->pixels=NULL;j->reader=j->writer=-1; }
static int desk_capture_job_poll(struct desk_capture_job *j) { atomic_fetch_add(&polls,1);if(!atomic_load(&hold_child))j->retiring_pid=0;return 0; }
static int test_create(pthread_t *t,const pthread_attr_t *a,void *(*fn)(void *),void *p) { if(++create_calls==fail_create)return EAGAIN;return pthread_create(t,a,fn,p); }
long srv_futex_wait(uint32_t *,uint32_t,uint64_t);
static pthread_mutex_t futex_lock=PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t futex_ready=PTHREAD_COND_INITIALIZER;
/* Portable host adapter for atomic compare-and-sleep. Guest VMs exercise the
 * real process-scoped futex syscall and its separate kernel regressions. */
long srv_futex_wake(uint32_t *p,uint64_t count) {
    (void)p;assert(count==1);atomic_fetch_add(&wakes,1);
    pthread_mutex_lock(&futex_lock);pthread_cond_broadcast(&futex_ready);pthread_mutex_unlock(&futex_lock);return 0;
}
/* This fixture tests thread/event ownership, not a second copy of the IPC
 * protocol. Its typed backend adapters check delegation and retain the original
 * stall/race assertions. test_desk_launch_owner and loaded guests run the real
 * owner framing/ledger/EOF/retirement implementation. */
static atomic_uint owner_starts,owner_finishes;
static int test_owner_start(struct desk_launch_owner *o) {
    *o=(struct desk_launch_owner){.pid=100,.reader=-1,.writer=-1};atomic_fetch_add(&owner_starts,1);return 0;
}
static long test_owner_launch(struct desk_launch_owner *o,const char *program,const char *role,const char *path,const char *bundle,const struct srv_profile_session *profile,struct desk_file_identity identity) {
    assert(!identity.device && !identity.inode);
    assert(o->pid==100 && !strcmp(program,"/fat/bin/desktools") && !strcmp(role,"files") && !*bundle && !strcmp(path,"test") && !strcmp(profile->home,"/fat/home"));
    assert(!pthread_equal(pthread_self(),ui_thread));atomic_fetch_add(&launches,1);return 42;
}
static long test_owner_wait(struct desk_launch_owner *o,uint64_t pid,uint64_t *status,uint64_t flags) {
    assert(o->pid==100);return srv_wait(pid,status,flags);
}
static int test_owner_finish(struct desk_launch_owner *o) {
    assert(o->pid==100);o->pid=0;atomic_fetch_add(&owner_finishes,1);return 0;
}
#define desk_launch_owner_start test_owner_start
#define desk_launch_owner_launch_bundle test_owner_launch
#define desk_launch_owner_wait test_owner_wait
#define desk_launch_owner_finish test_owner_finish
#define pthread_create test_create
long srv_stat(const char *path,struct srv_stat *st) { (void)path;(void)st;assert(0);return -1; }
#include "../userspace/deskd/lifecycle_worker.h"
#undef pthread_create
#undef desk_launch_owner_start
#undef desk_launch_owner_launch_bundle
#undef desk_launch_owner_wait
#undef desk_launch_owner_finish
static struct lifecycle_worker *race_worker;
static atomic_uint inject;
long srv_futex_wait(uint32_t *p,uint32_t expected,uint64_t ticks) {
    assert(!expected && !ticks);atomic_fetch_add(&waits,1);
    /* Publish between the worker's empty scan and kernel compare-and-sleep. */
    unsigned action=atomic_exchange(&inject,0);
    if(action==4)return -EINTR;
    if(action==1)life_queue(race_worker,&race_worker->launch[0].state,LIFE_QUEUED);
    if(action==2)life_queue(race_worker,&race_worker->stop,1);
    if(action==3) {life_publish(&race_worker->report_stop,1);life_notify(&race_worker->report_event);}
    pthread_mutex_lock(&futex_lock);
    if(__atomic_load_n(p,__ATOMIC_ACQUIRE)!=expected){pthread_mutex_unlock(&futex_lock);return -EAGAIN;}
    while(__atomic_load_n(p,__ATOMIC_ACQUIRE)==expected)pthread_cond_wait(&futex_ready,&futex_lock);
    pthread_mutex_unlock(&futex_lock);return 0;
}
static void await_state(unsigned *p,unsigned value) { for(unsigned n=0;n<5000;n++){if(life_state(p)==value)return;nap();}assert(!"state deadline"); }
static void await_count(atomic_uint *p,unsigned value) { for(unsigned n=0;n<5000;n++){if(atomic_load(p)>=value)return;nap();}assert(!"counter deadline"); }
static void default_documents(struct lifecycle_worker *worker) {
    char temporary[]="/tmp/srvros-handlers-XXXXXX",path[SRV_BUNDLE_PATH],id[SRV_BUNDLE_ID];
    assert(mkdtemp(temporary));
    char *home=realpath(temporary,NULL);assert(home);
    struct srv_profile_session profile;
    assert(srv_profile_session_init(&profile,home,"12345678-1234-4234-8234-123456789abc"));
    struct life_document *job=&worker->document[0];
    assert(life_document_submit(worker,DOCUMENT_SAVE,0,&profile,"/file.TXT","srvros.text",(struct desk_file_identity){23,99}));
    await_state(&job->state,LIFE_DONE);assert(job->result);life_publish(&job->state,LIFE_IDLE);
    assert(life_document_submit(worker,DOCUMENT_OPEN,0,&profile,"/different.txt","",(struct desk_file_identity){23,99}));
    await_state(&job->state,LIFE_DONE);assert(job->identity.device==23 && job->identity.inode==99 && job->result && job->preferred.application==DESK_APP_TEXT);
    life_publish(&job->state,LIFE_IDLE);
    assert(life_document_submit(worker,DOCUMENT_SAVE,0,&profile,"/file.txt","srvros.preview",(struct desk_file_identity){23,99}));
    await_state(&job->state,LIFE_DONE);assert(!job->result);life_publish(&job->state,LIFE_IDLE);
    assert(srv_bundle_document_default(home,"/file.TXT",id) && !strcmp(id,"srvros.text"));
    assert(!srv_bundle_document_default(home,"/other.bmp",id));
    assert(life_document_submit(worker,DOCUMENT_CHOOSE,7,&profile,"/file.txt","",(struct desk_file_identity){23,99}));
    await_state(&job->state,LIFE_DONE);
    assert(job->origin==7 && job->options.count==1 && job->options.preferred==0 && job->options.saved);
    life_publish(&job->state,LIFE_IDLE);
    /* A profile carried to a base image can still clear the missing editor. */
    assert(srv_bundle_set_document_default(home,"/file.txt","srvros.gtkeditor"));
    assert(life_document_submit(worker,DOCUMENT_OPEN,0,&profile,"/file.TXT","",(struct desk_file_identity){23,99}));
    await_state(&job->state,LIFE_DONE);assert(!job->result && !*job->preferred.id);
    life_publish(&job->state,LIFE_IDLE);
    assert(life_document_submit(worker,DOCUMENT_CHOOSE,7,&profile,"/file.txt","",(struct desk_file_identity){23,99}));
    await_state(&job->state,LIFE_DONE);
    assert(job->options.count==1 && job->options.preferred==-1 && job->options.saved);
    assert(job->options.items[0].application==DESK_APP_TEXT);
    life_publish(&job->state,LIFE_IDLE);
    assert(life_document_submit(worker,DOCUMENT_SAVE,0,&profile,"/file.txt","",(struct desk_file_identity){23,99}));
    await_state(&job->state,LIFE_DONE);assert(job->result);life_publish(&job->state,LIFE_IDLE);
    assert(!srv_bundle_document_default(home,"/file.txt",id));
    static const char *const directories[]={"/.config/srvros/handlers","/.config/srvros","/.config",""};
    for(unsigned i=0;i<sizeof(directories)/sizeof(*directories);i++) {
        int length=snprintf(path,sizeof(path),"%s%s",home,directories[i]);
        assert(length>0 && length<(int)sizeof(path) && !rmdir(path));
    }
    free(home);
}
static void launch_record(struct lifecycle_worker *w) { w->launch[0].application=1;w->launch[0].child_slot=3;strcpy(w->launch[0].path,"test");strcpy(w->launch[0].home,"/fat/home");assert(srv_profile_session_init(&w->launch[0].profile,"/fat/home",NULL)); }
static atomic_uint joined;
static void *stop_worker(void *p) {assert(!life_stop(p));assert(!test_owner_finish(&((struct lifecycle_worker *)p)->owner));atomic_store(&joined,1);return NULL;}
int main(void) {
    ui_thread=pthread_self();
    alarm(15);
    struct lifecycle_worker w={0};unsigned before=atomic_load(&waits);
    assert(!life_start(&w,1));await_count(&waits,before+2);
    before=atomic_load(&waits);unsigned slept=atomic_load(&sleeps);
    for(unsigned n=0;n<30;n++)nap();
    assert(atomic_load(&waits)==before && atomic_load(&sleeps)==slept); /* no idle timer */
    default_documents(&w);
    launch_record(&w);assert(!life_reserved(&w,3));atomic_store(&hold_launch_log,1);
    life_queue(&w,&w.launch[0].state,LIFE_QUEUED);await_count(&launch_logs,1);
    /* A stalled diagnostic writer retains its job; the UI side keeps running. */
    assert(life_reserved(&w,3) && life_state(&w.launch[0].state)==LIFE_QUEUED);
    atomic_store(&hold_launch_log,0);
    await_state(&w.launch[0].state,LIFE_DONE);assert(life_reserved(&w,3));assert(w.launch[0].pid==42 && atomic_load(&launches)==1 && atomic_load(&launch_logs)==1);
    w.memory[0].width=280;w.memory[0].height=240;life_queue(&w,&w.memory[0].state,LIFE_QUEUED);
    await_state(&w.memory[0].state,LIFE_DONE);assert(atomic_load(&allocations)==1 && !atomic_load(&frees));
    life_queue(&w,&w.memory[0].discard,1);await_state(&w.memory[0].state,LIFE_RETIRED);assert(atomic_load(&frees)==1);
    struct loop_trace trace={1};struct operation_trace op={7};assert(life_report_submit(&w,&trace,&op));
    await_count(&reports,1);await_state(&w.report_state,LIFE_IDLE);
    /* A real stalled consumer retains its slot. The UI can fill the bounded
     * ring without waiting, cannot overwrite the emitting record, and recovers
     * after the sink resumes. Empty-queue/wakeup semantics remain unchanged. */
    atomic_store(&hold_console,1);assert(life_log_submit(&w,"retained UI log\n"));
    await_count(&console_calls,1);
    for(unsigned n=1;n<LIFE_LOG_SLOTS;n++)assert(life_log_submit(&w,"retained UI log\n"));
    assert(!life_log_submit(&w,"overflow\n") && w.log_dropped==1);
    assert(life_state(&w.logs[0].state)==LIFE_QUEUED && !strcmp(w.logs[0].text,"retained UI log\n"));
    atomic_store(&hold_console,0);await_count(&console_calls,LIFE_LOG_SLOTS);
    await_state(&w.logs[LIFE_LOG_SLOTS-1].state,LIFE_IDLE);
    assert(life_log_submit(&w,"retained UI log\n"));await_count(&console_calls,LIFE_LOG_SLOTS+1);
    await_state(&w.logs[0].state,LIFE_IDLE);
    atomic_store(&hold_reap,1);assert(life_reap_submit(&w,77));await_count(&reap_calls,1);
    assert(life_state(&w.reap[0].state)==LIFE_RUNNING);
    assert(w.reap[0].queued_us && w.reap[0].begin_us>=w.reap[0].queued_us);
    long reaped=0;uint64_t status=0;
    for(unsigned n=0;n<100;n++) {
        assert(life_reap_pending(&w,77) && !life_reap_submit(&w,77));
        assert(!life_reap_take(&w,77,&reaped,&status));
    }
    atomic_store(&hold_reap,0);await_state(&w.reap[0].state,LIFE_DONE);
    assert(w.reap[0].end_us>=w.reap[0].begin_us);
    assert(life_reap_take(&w,77,&reaped,&status) && reaped==77 && status==9);
    assert(!life_reap_pending(&w,77) && !life_reap_take(&w,77,&reaped,&status));
    assert(atomic_load(&reap_calls)==1);
    atomic_store(&hold_child,1);struct desk_capture_job j={.busy=1,.reader=3,.writer=4,.pid=9,.pixels=storage};
    assert(life_capture_submit(&w,&j,1) && !j.pixels && j.busy && j.reader==-1);
    await_count(&polls,3);assert(life_state(&w.capture.state)==LIFE_QUEUED && atomic_load(&closes)==1 && !life_capture_take(&w,&j));
    assert(atomic_load(&sleeps)>slept);atomic_store(&hold_child,0);
    await_state(&w.capture.state,LIFE_DONE);assert(life_capture_take(&w,&j)==1 && !j.retiring_pid);
    atomic_store(&hold_prepare,1);
    assert(life_prepare_submit(&w,&j,280,240,"/test.bmp"));await_count(&prepare_calls,1);
    int prepared=1;
    for(unsigned n=0;n<100;n++) {
        assert(j.busy && !j.pixels && !j.pid);
        assert(!life_prepare_submit(&w,&j,280,240,"/test.bmp"));
        assert(!life_prepare_take(&w,&j,&prepared));
    }
    atomic_store(&hold_prepare,0);await_state(&w.prepare.state,LIFE_DONE);
    assert(life_prepare_take(&w,&j,&prepared) && !prepared && j.pixels==storage && j.pid==9);
    assert(!life_prepare_take(&w,&j,&prepared));
    assert(life_capture_submit(&w,&j,-1));await_state(&w.capture.state,LIFE_DONE);
    assert(life_capture_take(&w,&j)==-1 && !j.pixels && !j.retiring_pid);
    /* Stop cannot release an admitted screenshot child before it retires. */
    atomic_store(&hold_child,1);j=(struct desk_capture_job){.busy=1,.reader=3,.writer=4,.pid=10,.pixels=storage};
    unsigned prior_polls=atomic_load(&polls);assert(life_capture_submit(&w,&j,1));await_count(&polls,prior_polls+2);
    pthread_t stopper;assert(!pthread_create(&stopper,NULL,stop_worker,&w));
    for(unsigned n=0;n<10;n++)nap();
    assert(!atomic_load(&joined) && life_state(&w.capture.state)==LIFE_QUEUED);
    atomic_store(&hold_child,0);assert(!pthread_join(stopper,NULL) && atomic_load(&joined));
    assert(life_state(&w.capture.state)==LIFE_DONE);
    /* Work already queued before thread creation is not lost. */
    w=(struct lifecycle_worker){0};launch_record(&w);before=atomic_load(&wakes);
    life_queue(&w,&w.launch[0].state,LIFE_QUEUED);
    w.memory[0].width=280;w.memory[0].height=240;
    life_queue(&w,&w.memory[0].state,LIFE_QUEUED);life_queue(&w,&w.memory[0].discard,1);
    assert(atomic_load(&wakes)==before+1); /* Coalescing retains all jobs. */
    assert(!life_start(&w,0));await_state(&w.launch[0].state,LIFE_DONE);await_state(&w.memory[0].state,LIFE_RETIRED);
    assert(atomic_load(&allocations)==2 && atomic_load(&frees)==2);assert(!life_stop(&w));assert(!test_owner_finish(&w.owner));
    /* Work and stop racing immediately before futex wait cannot be lost. */
    w=(struct lifecycle_worker){0};launch_record(&w);race_worker=&w;atomic_store(&inject,1);
    assert(!life_start(&w,0));await_state(&w.launch[0].state,LIFE_DONE);assert(!life_stop(&w));assert(!test_owner_finish(&w.owner));
    w=(struct lifecycle_worker){0};race_worker=&w;atomic_store(&inject,2);
    assert(!life_start(&w,0));assert(!pthread_join(w.thread,NULL));assert(life_state(&w.stop));assert(!test_owner_finish(&w.owner));
    w=(struct lifecycle_worker){0};race_worker=&w;atomic_store(&inject,3);
    assert(!pthread_create(&w.report_thread,NULL,life_report_thread,&w));assert(!pthread_join(w.report_thread,NULL));
    /* Refused/interrupted waits retain the old retry cadence, not a spin. */
    w=(struct lifecycle_worker){0};race_worker=&w;atomic_store(&inject,4);slept=atomic_load(&sleeps);before=atomic_load(&waits);
    assert(!life_start(&w,0));await_count(&waits,before+2);assert(atomic_load(&sleeps)==slept+1);assert(!life_stop(&w));assert(!test_owner_finish(&w.owner));
    /* A failed second thread creation must wake/join its sleeping reporter. */
    w=(struct lifecycle_worker){0};fail_create=create_calls+2;assert(life_start(&w,1)==EAGAIN && !w.report_started);
    /* A gated signal cannot block the UI, lose PID ownership, duplicate, or
     * let shutdown release worker storage while the syscall is in flight. */
    w=(struct lifecycle_worker){0};race_worker=NULL;atomic_store(&inject,0);
    atomic_store(&hold_kill,1);atomic_store(&joined,0);
    assert(!life_start(&w,0));assert(life_terminate_submit(&w,55));await_count(&kill_calls,1);
    for(unsigned n=0;n<100;n++) {
        assert(life_terminate_submit(&w,55) && life_terminate_pending(&w,55));
        assert(life_state(&w.terminate[0].state)==LIFE_QUEUED);
    }
    assert(atomic_load(&kill_calls)==1 && !atomic_load(&kill_logs));
    assert(!pthread_create(&stopper,NULL,stop_worker,&w));
    for(unsigned n=0;n<10;n++)nap();
    assert(!atomic_load(&joined) && !life_terminate_submit(&w,56));
    atomic_store(&hold_kill,0);assert(!pthread_join(stopper,NULL));
    assert(atomic_load(&joined) && atomic_load(&kill_calls)==1 && atomic_load(&kill_logs)==1);
    assert(life_state(&w.terminate[0].state)==LIFE_DONE && w.terminate[0].result==-7);
    assert(atomic_load(&owner_starts)==atomic_load(&owner_finishes));
    puts("lifecycle-wait: PASS idle blocking, launch/allocation/discard/report notifications, capture retry/ownership, prewait publication/stop races and creation-failure join");
}
